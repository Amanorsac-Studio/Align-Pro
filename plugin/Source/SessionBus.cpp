#include "SessionBus.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

SessionBus& SessionBus::get()
{
    // Deliberately leaked: a function-local static would be destroyed during static destruction,
    // possibly after the host deleted the MessageManager and while a callAsync lambda that
    // captured `this` is still queued. The thread is stopped by the last unregisterInstance().
    static SessionBus* bus = new SessionBus();
    return *bus;
}

SessionBus::SessionBus() : juce::Thread("AlignPro Analysis") {}

SessionBus::~SessionBus() { stopThread(5000); }

void SessionBus::stopAnalysisThread()
{
    // The engine cannot be interrupted mid-analysis; wait for it rather than killing the thread
    // (a killed thread would leave the mutexes / job in an undefined state).
    signalThreadShouldExit();
    stopThread(30000);
    analysing_.store(false);
}

// ---- registry ------------------------------------------------------------------------------

int SessionBus::registerInstance(SnapshotFn snapshot, double sampleRate)
{
    int id = -1;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        id = nextId_++;
        Instance inst;
        inst.info.id = id;
        inst.info.name = "Track " + std::to_string(id);
        inst.info.sampleRate = sampleRate;
        inst.snapshot = std::move(snapshot);
        instances_.push_back(std::move(inst));
    }
    notifySettingsChanged();
    return id;
}

void SessionBus::unregisterInstance(int id)
{
    bool lastOne = false;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [id](const Instance& i) { return i.info.id == id; }),
                         instances_.end());
        lastOne = instances_.empty();
    }

    // Drop the track from the kept captures so a manual regrouping cannot resurrect it.
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        if (lastOne)
            lastJob_.reset();
        else if (lastJob_ != nullptr)
        {
            auto copy = std::make_shared<Job>();
            copy->settings = lastJob_->settings;
            for (size_t i = 0; i < lastJob_->captures.size(); ++i)
            {
                if (lastJob_->captures[i].trackId == id)
                    continue;
                copy->buffers.push_back(lastJob_->buffers[i]);
                copy->captures.push_back(lastJob_->captures[i]);
            }
            for (size_t i = 0; i < copy->captures.size(); ++i)
            {
                copy->captures[i].samples    = copy->buffers[i].data();
                copy->captures[i].numSamples = copy->buffers[i].size();
            }
            lastJob_ = copy;
        }
    }

    if (lastOne)
    {
        stopAnalysisThread();   // nothing left to analyse; do not outlive the host's teardown
        {
            std::lock_guard<std::mutex> lock(analysisMutex_);
            status_ = {};
        }
        std::vector<bool> none;
        publish({}, false, &none);
    }
    else
    {
        alignpro::SessionAnalysis a;
        std::vector<bool> flags;
        bool present = false;
        {
            std::lock_guard<std::mutex> lock(analysisMutex_);
            a = analysis_;
            flags = manualReference_;
            for (auto& t : a.tracks)
                present = present || t.trackId == id;
            for (auto& g : a.groups)
                present = present || std::find(g.trackIds.begin(), g.trackIds.end(), id) != g.trackIds.end();
        }
        if (present)
        {
            eraseTrack(a, flags, id);
            publish(std::move(a), false, &flags);
        }
    }
    notifySettingsChanged();
}

void SessionBus::setInstanceName(int id, const std::string& name, bool byUser, const std::string& source)
{
    if (name.empty())
        return;
    const std::string src = ! source.empty() ? source : byUser ? std::string("user") : std::string("host");
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        bool found = false, changed = false;
        for (auto& i : instances_)
            if (i.info.id == id)
            {
                found = true;
                if (i.info.userNamed && ! byUser)
                    return;   // the user's name wins over a later host-provided one
                changed = i.info.name != name || i.info.nameSource != src;
            }
        if (! found || ! changed)
            return;
    }
    if (byUser)
        pushUndo("rename to \"" + juce::String(name) + "\"");
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for (auto& i : instances_)
            if (i.info.id == id)
            {
                i.info.name = name;
                i.info.userNamed = i.info.userNamed || byUser;
                i.info.nameSource = src;
            }
    }
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        for (auto& t : analysis_.tracks)
            if (t.trackId == id)
                t.name = name;
        ++version_;
    }
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        if (lastJob_ != nullptr)
            for (auto& c : lastJob_->captures)
                if (c.trackId == id)
                    c.name = name;
    }
    notifyAnalysisChanged();
    notifySettingsChanged();
}

std::string SessionBus::instanceName(int id) const
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    for (auto& i : instances_)
        if (i.info.id == id)
            return i.info.name;
    return {};
}

bool SessionBus::isUserNamed(int id) const
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    for (auto& i : instances_)
        if (i.info.id == id)
            return i.info.userNamed;
    return false;
}

std::string SessionBus::nameSource(int id) const
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    for (auto& i : instances_)
        if (i.info.id == id)
            return i.info.nameSource;
    return "default";
}

void SessionBus::setInstanceSampleRate(int id, double sampleRate)
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    for (auto& i : instances_)
        if (i.info.id == id)
            i.info.sampleRate = sampleRate;
}

std::vector<SessionBus::InstanceInfo> SessionBus::instances() const
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    std::vector<InstanceInfo> out;
    out.reserve(instances_.size());
    for (auto& i : instances_)
        out.push_back(i.info);
    return out;
}

// ---- analysis ------------------------------------------------------------------------------

bool SessionBus::requestAlignAll(const alignpro::EngineSettings& settings)
{
    if (analysing_.exchange(true))
        return false;

    auto job = std::make_unique<Job>();
    job->settings = settings;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        job->buffers.reserve(instances_.size());
        for (auto& inst : instances_)
        {
            std::vector<float> buf;
            if (inst.snapshot)
                inst.snapshot(buf);
            job->buffers.push_back(std::move(buf));
            alignpro::TrackCapture c;
            c.trackId = inst.info.id;
            c.name = inst.info.name;
            job->captures.push_back(c);
            job->settings.time.sampleRate  = inst.info.sampleRate;
            job->settings.phase.sampleRate = inst.info.sampleRate;
        }
    }
    for (size_t i = 0; i < job->captures.size(); ++i)
    {
        job->captures[i].samples    = job->buffers[i].data();
        job->captures[i].numSamples = job->buffers[i].size();
    }

    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        const int n = (int) job->captures.size();
        status_ = "Analysing " + juce::String(n) + (n == 1 ? " track" : " tracks")
                + " - grouping, time alignment, phase match...";
    }
    job_ = std::move(job);
    notifySettingsChanged();
    stopThread(2000);
    startThread();
    return true;
}

void SessionBus::run()
{
    if (job_ == nullptr)
    {
        analysing_.store(false);
        return;
    }
    const bool fresh = job_->groups.empty();
    alignpro::AlignmentEngine engine(job_->settings);
    alignpro::SessionAnalysis result = fresh ? engine.analyze(job_->captures)
                                             : engine.analyzeWithGroups(job_->captures, job_->groups);
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        lastJob_ = std::shared_ptr<Job>(std::move(job_));
        lastJob_->groups.clear();
    }
    if (threadShouldExit())
    {
        {
            std::lock_guard<std::mutex> lock(analysisMutex_);
            status_ = {};   // the "Analysing..." text must not survive an abandoned job
        }
        analysing_.store(false);
        return;
    }
    if (fresh)
    {
        // A fresh ALIGN ALL re-picks every reference (earliest arrival): no manual overrides left,
        // and the undo history refers to a session that no longer exists.
        clearUndoHistory();
        std::vector<bool> none;
        publish(std::move(result), true, &none);
    }
    else
        publish(std::move(result), true);
    analysing_.store(false);
    notifySettingsChanged();
}

bool SessionBus::canReanalyse(const std::vector<alignpro::TrackGroup>& groups) const
{
    std::lock_guard<std::mutex> lock(lastJobMutex_);
    if (lastJob_ == nullptr || lastJob_->captures.empty())
        return false;
    for (auto& g : groups)
        for (int id : g.trackIds)
        {
            bool found = false;
            for (auto& c : lastJob_->captures)
                found = found || c.trackId == id;
            if (! found)
                return false;
        }
    return true;
}

bool SessionBus::reanalyseWithGroups(const std::vector<alignpro::TrackGroup>& groups)
{
    if (! canReanalyse(groups))
        return false;
    std::shared_ptr<Job> last;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        last = lastJob_;
    }
    if (analysing_.exchange(true))
        return false;

    auto job = std::make_unique<Job>();
    job->settings = last->settings;
    job->buffers  = last->buffers;
    job->captures = last->captures;
    for (size_t i = 0; i < job->captures.size(); ++i)
    {
        job->captures[i].samples    = job->buffers[i].data();
        job->captures[i].numSamples = job->buffers[i].size();
    }
    job->groups = groups;
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        status_ = "Re-analysing with manual groups...";
    }
    job_ = std::move(job);
    notifySettingsChanged();
    stopThread(2000);
    startThread();
    return true;
}

void SessionBus::recomputeDerived(alignpro::SessionAnalysis& a) const
{
    for (auto& t : a.tracks)
    {
        t.isReference = false;
        t.groupIndex = -1;
    }
    for (size_t g = 0; g < a.groups.size(); ++g)
        for (int id : a.groups[g].trackIds)
            for (auto& t : a.tracks)
                if (t.trackId == id)
                {
                    t.groupIndex  = (int) g;
                    t.isReference = (a.groups[g].referenceTrackId == id);
                }

    float sumB = 0, sumA = 0;
    int n = 0;
    double maxNeg = 0.0;
    for (auto& t : a.tracks)
    {
        if (t.groupIndex < 0 || t.isReference)
            continue;
        sumB += t.alignment.correlationBefore;
        sumA += t.alignment.correlationAfter;
        ++n;
        maxNeg = std::max(maxNeg, -t.alignment.delaySamples);
    }
    // Global values come from the engine (or the demo); only derive them when they are missing.
    if (n > 0 && a.globalCorrelationBefore == 0.0f && a.globalCorrelationAfter == 0.0f)
    {
        a.globalCorrelationBefore = sumB / (float) n;
        a.globalCorrelationAfter  = sumA / (float) n;
    }
    a.requiredLookaheadSamples = maxNeg;
}

void SessionBus::eraseTrack(alignpro::SessionAnalysis& a, std::vector<bool>& flags, int trackId)
{
    // matrices: drop row + column of the track
    const size_t N = a.tracks.size();
    size_t idx = N;
    for (size_t i = 0; i < N; ++i)
        if (a.tracks[i].trackId == trackId)
            idx = i;
    if (idx < N)
    {
        auto shrink = [N, idx](std::vector<float>& m)
        {
            if (m.size() != N * N)
            {
                m.clear();
                return;
            }
            std::vector<float> out;
            out.reserve((N - 1) * (N - 1));
            for (size_t i = 0; i < N; ++i)
                for (size_t j = 0; j < N; ++j)
                    if (i != idx && j != idx)
                        out.push_back(m[i * N + j]);
            m = std::move(out);
        };
        shrink(a.relationMatrix);
        shrink(a.correlationBefore);
        shrink(a.correlationAfter);
        a.tracks.erase(a.tracks.begin() + (long) idx);
    }

    std::vector<alignpro::TrackGroup> groups;
    std::vector<bool> newFlags;
    for (size_t gi = 0; gi < a.groups.size(); ++gi)
    {
        auto g = a.groups[gi];
        g.trackIds.erase(std::remove(g.trackIds.begin(), g.trackIds.end(), trackId), g.trackIds.end());
        if (g.trackIds.empty())
            continue;
        const bool refRemoved = g.referenceTrackId == trackId;
        if (refRemoved)
            g.referenceTrackId = g.trackIds.front();
        groups.push_back(g);
        newFlags.push_back(gi < flags.size() && flags[gi] && ! refRemoved);
    }
    a.groups = std::move(groups);
    flags = std::move(newFlags);
}

void SessionBus::publish(alignpro::SessionAnalysis analysis, bool fromAnalysis, const std::vector<bool>* flags)
{
    recomputeDerived(analysis);
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        analysis_ = std::move(analysis);
        if (flags != nullptr)
            manualReference_ = *flags;
        manualReference_.resize(analysis_.groups.size(), false);
        if (fromAnalysis)
        {
            const int groups = (int) analysis_.groups.size();
            status_ = analysis_.tracks.empty() ? juce::String("No captures yet / Play 10 s of audio through every instance, then ALIGN ALL")
                    : groups == 0             ? juce::String("Analysis complete / No related mics found - group tracks by hand")
                                              : juce::String("Alignment complete / All groups aligned");
        }
        ++version_;
    }
    notifyAnalysisChanged();
}

void SessionBus::postToMessageThread(std::function<void()> fn)
{
    // callAsync() would create a MessageManager on demand; during host shutdown (or from a
    // headless setStateInformation) there is none and creating one is wrong. Drop the
    // notification instead: listeners re-pull on their next timer tick / version check anyway.
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return;
    juce::MessageManager::callAsync(std::move(fn));
}

void SessionBus::notifyAnalysisChanged()
{
    // `this` is the never-destroyed singleton; listeners_ is lock-protected and every listener
    // removes itself before it dies, so a late delivery can only reach live objects.
    postToMessageThread([this] { listeners_.call([](Listener& l) { l.sessionAnalysisChanged(); }); });
}

void SessionBus::notifySettingsChanged()
{
    postToMessageThread([this] { listeners_.call([](Listener& l) { l.sessionSettingsChanged(); }); });
}

alignpro::SessionAnalysis SessionBus::getAnalysis() const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    return analysis_;
}

std::vector<bool> SessionBus::manualReferenceFlags() const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    return manualReference_;
}

bool SessionBus::getTrackAnalysis(int trackId, alignpro::TrackAnalysis& out) const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    for (auto& t : analysis_.tracks)
        if (t.trackId == trackId)
        {
            out = t;
            return true;
        }
    return false;
}

void SessionBus::setAnalysis(alignpro::SessionAnalysis analysis)
{
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        status_ = "Alignment complete / All groups aligned";
    }
    std::vector<bool> none;
    publish(std::move(analysis), false, &none);
}

void SessionBus::clearAnalysis()
{
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        status_ = {};
    }
    std::vector<bool> none;
    publish({}, false, &none);
}

void SessionBus::resetSession()
{
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        lastJob_.reset();
    }
    clearUndoHistory();
    clearAnalysis();
    notifySettingsChanged();
}

// ---- undo ------------------------------------------------------------------------------------

void SessionBus::pushUndo(const juce::String& label)
{
    Snapshot s;
    s.label = label;
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        s.analysis = analysis_;
        s.flags    = manualReference_;
    }
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for (auto& i : instances_)
            s.names.push_back({ i.info.id, i.info.name, i.info.nameSource, i.info.userNamed });
    }
    std::lock_guard<std::mutex> lock(undoMutex_);
    undo_.push_back(std::move(s));
    if ((int) undo_.size() > kMaxUndo)
        undo_.erase(undo_.begin(), undo_.begin() + ((int) undo_.size() - kMaxUndo));
}

bool SessionBus::canUndo() const
{
    std::lock_guard<std::mutex> lock(undoMutex_);
    return ! undo_.empty();
}

juce::String SessionBus::undoLabel() const
{
    std::lock_guard<std::mutex> lock(undoMutex_);
    return undo_.empty() ? juce::String() : undo_.back().label;
}

void SessionBus::clearUndoHistory()
{
    std::lock_guard<std::mutex> lock(undoMutex_);
    undo_.clear();
}

juce::String SessionBus::undo()
{
    if (analysing_.load())
        return {};   // a re-analysis is about to publish: undoing now would be overwritten
    Snapshot s;
    {
        std::lock_guard<std::mutex> lock(undoMutex_);
        if (undo_.empty())
            return {};
        s = std::move(undo_.back());
        undo_.pop_back();
    }
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for (auto& i : instances_)
            for (auto& n : s.names)
                if (n.id == i.info.id)
                {
                    i.info.name       = n.name;
                    i.info.nameSource = n.source;
                    i.info.userNamed  = n.userNamed;
                }
    }
    // the analysis / capture names follow the registry
    for (auto& t : s.analysis.tracks)
        for (auto& n : s.names)
            if (n.id == t.trackId)
                t.name = n.name;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        if (lastJob_ != nullptr)
            for (auto& c : lastJob_->captures)
                for (auto& n : s.names)
                    if (n.id == c.trackId)
                        c.name = n.name;
    }
    publish(std::move(s.analysis), false, &s.flags);
    notifySettingsChanged();
    return s.label;
}

juce::String SessionBus::statusText() const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    return status_;
}

// ---- manual overrides ----------------------------------------------------------------------

void SessionBus::setReference(int groupIdx, int trackId)
{
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
    auto& g = a.groups[(size_t) groupIdx];
    if (std::find(g.trackIds.begin(), g.trackIds.end(), trackId) == g.trackIds.end())
        return;
    pushUndo("reference change");
    g.referenceTrackId = trackId;
    flags.resize(a.groups.size(), false);
    flags[(size_t) groupIdx] = true;

    // Re-base delays so the new reference sits at 0 and the others keep their relative offset.
    double refDelay = 0.0;
    for (auto& t : a.tracks)
        if (t.trackId == trackId)
            refDelay = t.alignment.delaySamples;
    for (int id : g.trackIds)
        for (auto& t : a.tracks)
            if (t.trackId == id)
            {
                t.alignment.delaySamples -= refDelay;
                t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / a.sampleRate;
                if (id == trackId)
                {
                    t.alignment.polarityInverted = false;
                    t.alignment.delaySamples = 0.0;
                    t.alignment.delayMs = 0.0;
                }
            }
    // Publish the re-based estimate immediately, then refine with a real re-analysis.
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

void SessionBus::moveTrackToGroup(int trackId, int groupIdx)
{
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
    pushUndo("move to group " + juce::String(groupIdx + 1));
    for (auto& g : a.groups)
        g.trackIds.erase(std::remove(g.trackIds.begin(), g.trackIds.end(), trackId), g.trackIds.end());
    auto& target = a.groups[(size_t) groupIdx];
    target.trackIds.push_back(trackId);
    if (target.referenceTrackId < 0
        || std::find(target.trackIds.begin(), target.trackIds.end(), target.referenceTrackId) == target.trackIds.end())
        target.referenceTrackId = target.trackIds.front();
    for (auto& g : a.groups)
        if (std::find(g.trackIds.begin(), g.trackIds.end(), g.referenceTrackId) == g.trackIds.end())
            g.referenceTrackId = g.trackIds.empty() ? -1 : g.trackIds.front();
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

void SessionBus::removeTrackFromGroups(int trackId)
{
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    pushUndo("remove from group");
    for (auto& g : a.groups)
        g.trackIds.erase(std::remove(g.trackIds.begin(), g.trackIds.end(), trackId), g.trackIds.end());
    for (auto& g : a.groups)
        if (std::find(g.trackIds.begin(), g.trackIds.end(), g.referenceTrackId) == g.trackIds.end())
            g.referenceTrackId = g.trackIds.empty() ? -1 : g.trackIds.front();
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

int SessionBus::addGroup()
{
    auto a = getAnalysis();
    pushUndo("add group");
    alignpro::TrackGroup g;
    g.name = "Group " + std::to_string(a.groups.size() + 1);
    a.groups.push_back(g);
    const int idx = (int) a.groups.size() - 1;
    publish(std::move(a), false);
    return idx;
}

void SessionBus::removeGroup(int groupIdx)
{
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
    pushUndo("remove group " + juce::String(groupIdx + 1));
    a.groups.erase(a.groups.begin() + groupIdx);
    flags.resize(a.groups.size() + 1, false);
    flags.erase(flags.begin() + groupIdx);
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

void SessionBus::renameGroup(int groupIdx, const std::string& name)
{
    auto a = getAnalysis();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size() || name.empty())
        return;
    pushUndo("group rename");
    a.groups[(size_t) groupIdx].name = name;
    publish(std::move(a), false);
}

void SessionBus::setDelayOverride(int trackId, double ms)
{
    auto a = getAnalysis();
    pushUndo("delay override");
    for (auto& t : a.tracks)
        if (t.trackId == trackId)
        {
            t.alignment.delayMs = ms;
            t.alignment.delaySamples = ms * a.sampleRate / 1000.0;
        }
    publish(std::move(a), false);
}

void SessionBus::setPolarityOverride(int trackId, bool inverted)
{
    auto a = getAnalysis();
    pushUndo("polarity change");
    for (auto& t : a.tracks)
        if (t.trackId == trackId)
            t.alignment.polarityInverted = inverted;
    publish(std::move(a), false);
}

// ---- global settings -----------------------------------------------------------------------

void SessionBus::setAmount(float amount01)
{
    const float v = std::clamp(amount01, 0.0f, 1.0f);
    if (std::abs(amount_.exchange(v) - v) > 1.0e-6f)
        notifySettingsChanged();
}

void SessionBus::setBypass(bool b)
{
    if (bypass_.exchange(b) != b)
        notifySettingsChanged();
}

void SessionBus::setListenBefore(bool b)
{
    if (listenBefore_.exchange(b) != b)
        notifySettingsChanged();
}

} // namespace alignpro_plugin
