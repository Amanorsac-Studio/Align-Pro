#include "SessionBus.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

namespace {
/// Tracks that leave their group play as recorded again.
void neutralise(alignpro::SessionAnalysis& a, const std::vector<int>& ids)
{
    for (auto& t : a.tracks)
        if (std::find(ids.begin(), ids.end(), t.trackId) != ids.end())
        {
            t.alignment.delaySamples = t.alignment.delayMs = 0.0;
            t.alignment.polarityInverted = false;
            t.alignment.correlationAfter = t.alignment.correlationBefore;
            t.correction = {};
            t.waveformAfter = t.waveformBefore;
        }
}
} // namespace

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

int SessionBus::registerInstance(const CaptureSource* source, double sampleRate)
{
    int id = -1;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        id = nextId_++;
        Instance inst;
        inst.info.id = id;
        inst.info.name = "Track " + std::to_string(id);
        inst.info.sampleRate = sampleRate;
        inst.source = source;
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
            linkCaptures(*copy);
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
    gatherCaptures(*job);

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
    const bool fresh = ! job_->manual;
    alignpro::AlignmentEngine engine(job_->settings);
    alignpro::SessionAnalysis result = fresh ? engine.analyze(job_->captures)
                                             : engine.analyzeWithGroups(job_->captures, job_->groups);
    std::vector<bool> flags = fresh ? std::vector<bool>() : manualReferenceFlags();
    if (fresh)   // a mic related to nothing else is not a group: it is listed under "not grouped"
        result.groups.erase(std::remove_if(result.groups.begin(), result.groups.end(),
                                           [](const alignpro::TrackGroup& g) { return g.trackIds.size() < 2; }),
                            result.groups.end());
    flags.resize(result.groups.size(), false);

    // An instance may have been removed while the engine was running.
    std::vector<int> gone;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for (auto& t : result.tracks)
            if (std::none_of(instances_.begin(), instances_.end(), [&t](const Instance& i) { return i.info.id == t.trackId; }))
                gone.push_back(t.trackId);
    }
    for (int id : gone)
    {
        eraseTrack(result, flags, id);
        for (size_t i = 0; i < job_->captures.size(); ++i)
            if (job_->captures[i].trackId == id)
            {
                job_->captures.erase(job_->captures.begin() + (long) i);
                job_->buffers.erase(job_->buffers.begin() + (long) i);
                break;
            }
    }
    linkCaptures(*job_);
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
    }
    publish(std::move(result), true, &flags);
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
    linkCaptures(*job);
    job->groups = groups;
    job->manual = true;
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
    // Always derived, so edits and removed tracks can never leave a stale session value behind.
    a.globalCorrelationBefore = n > 0 ? sumB / (float) n : 0.0f;
    a.globalCorrelationAfter  = n > 0 ? sumA / (float) n : 0.0f;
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
        {
            g.referenceTrackId = g.trackIds.front();
            rebaseGroup(a, g);
        }
        groups.push_back(g);
        newFlags.push_back(gi < flags.size() && flags[gi] && ! refRemoved);
    }
    a.groups = std::move(groups);
    flags = std::move(newFlags);
}

void SessionBus::publish(alignpro::SessionAnalysis analysis, bool fromAnalysis, const std::vector<bool>* flags)
{
    for (auto& g : analysis.groups)
        if (g.uid.empty())
            g.uid = juce::Uuid().toString().toStdString();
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
                    : groups == 0             ? juce::String("Analysis complete / No related mics found")
                                              : juce::String("Alignment complete");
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
        status_ = "Alignment complete";
        noAudio_.clear();
    }
    std::vector<bool> none;
    publish(std::move(analysis), false, &none);
}

void SessionBus::clearAnalysis()
{
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        status_ = {};
        noAudio_.clear();
    }
    std::vector<bool> none;
    publish({}, false, &none);
}

void SessionBus::resetSession()
{
    if (analysing_.load())
        return;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        lastJob_.reset();
    }
    clearUndoHistory();
    clearAnalysis();
    notifySettingsChanged();
}

// ---- captures --------------------------------------------------------------------------------

void SessionBus::linkCaptures(Job& job)
{
    for (size_t i = 0; i < job.captures.size(); ++i)
    {
        job.captures[i].samples    = job.buffers[i].empty() ? nullptr : job.buffers[i].data();
        job.captures[i].numSamples = job.buffers[i].size();
    }
}

void SessionBus::gatherCaptures(Job& job)
{
    const double sr = job.settings.time.sampleRate;
    std::vector<int> silent;
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        const size_t n = instances_.size();
        std::vector<Capture> live(n);
        std::vector<juce::Range<juce::int64>> ranges(n);
        std::vector<bool> isLive(n, false), isOffline(n, false);
        for (size_t i = 0; i < n; ++i)
        {
            alignpro::TrackCapture c;
            c.trackId = instances_[i].info.id;
            c.name    = instances_[i].info.name;
            job.captures.push_back(c);
            // a second project open at another rate shares this process: it cannot be compared
            if (instances_[i].source == nullptr || std::abs(instances_[i].info.sampleRate - sr) > 1.0)
                continue;
            isOffline[i] = instances_[i].source->offlineRange(ranges[i]);
            isLive[i]    = ! isOffline[i];
        }
        job.buffers.resize(n);

        // ---- live captures: the copies are taken one after another while audio may be running,
        // so each may end a few blocks later than the one before. Cut them at a common song
        // position. A loop jump in between makes the positions incomparable: try again.
        juce::int64 minEnd = 0, maxEnd = 0;
        bool anyTimed = false;
        auto endOf = [](const Capture& c) { return c.start + (juce::int64) c.samples.size(); };
        for (int attempt = 0; attempt < 4; ++attempt)
        {
            anyTimed = false;
            for (size_t i = 0; i < n; ++i)
            {
                if (! isLive[i])
                    continue;
                live[i] = {};
                instances_[i].source->snapshotLive(live[i]);
                if (! live[i].timed || live[i].samples.empty())
                    continue;
                minEnd = anyTimed ? std::min(minEnd, endOf(live[i])) : endOf(live[i]);
                maxEnd = anyTimed ? std::max(maxEnd, endOf(live[i])) : endOf(live[i]);
                anyTimed = true;
            }
            if (! anyTimed || (double) (maxEnd - minEnd) < sr)
                break;
            juce::Thread::sleep(8);
        }
        const bool comparable = anyTimed && (double) (maxEnd - minEnd) < sr;
        size_t longest = 0;
        for (size_t i = 0; i < n; ++i)
            if (isLive[i])
            {
                auto& s = live[i].samples;
                if (comparable && live[i].timed)
                    s.resize(s.size() - std::min(s.size(), (size_t) (endOf(live[i]) - minEnd)));
                longest = std::max(longest, s.size());
            }
        // An instance that only just started listening must not shorten everybody else's capture.
        const size_t usable = std::min(longest / 4, (size_t) (2.0 * sr));
        size_t common = longest;
        for (size_t i = 0; i < n; ++i)
            if (isLive[i])
            {
                if (live[i].samples.empty() || live[i].samples.size() < usable)
                    live[i].samples.clear();
                else
                    common = std::min(common, live[i].samples.size());
            }
        for (size_t i = 0; i < n; ++i)
            if (isLive[i] && ! live[i].samples.empty())
                job.buffers[i].assign(live[i].samples.end() - (long) common, live[i].samples.end());

        // ---- ARA: every track is read at the same song position, whatever its regions look like
        juce::Range<juce::int64> all;
        for (size_t i = 0; i < n; ++i)
            if (isOffline[i] && ! ranges[i].isEmpty())
                all = all.isEmpty() ? ranges[i] : all.getUnionWith(ranges[i]);
        juce::int64 length = std::min<juce::int64>(all.getLength(), (juce::int64) (kOfflineSeconds * sr));
        juce::int64 from   = all.getStart();
        if (longest > 0 && comparable)
        {
            from   = minEnd - (juce::int64) common;   // mixed session: follow the live captures
            length = (juce::int64) common;
        }
        else if (all.getLength() > length)
        {
            // pick the busiest stretch of the song, not the count-in
            const auto step  = std::max<juce::int64>((juce::int64) sr, all.getLength() / 120);
            const int  count = (int) (all.getLength() / step);
            std::vector<double> score((size_t) count, 0.0);
            std::vector<float> rms;
            for (size_t i = 0; i < n; ++i)
            {
                if (! isOffline[i])
                    continue;
                rms.assign((size_t) count, 0.0f);
                instances_[i].source->probeOffline(all.getStart(), step, count, rms);
                const float top = *std::max_element(rms.begin(), rms.end());
                for (size_t k = 0; top > 1.0e-4f && k < score.size(); ++k)
                    score[k] += rms[k] / top;
            }
            const int span = juce::jlimit(1, count, (int) (length / step));
            double best = -1.0;
            for (int k = 0; k + span <= count; ++k)
            {
                double sum = 0.0;
                for (int j = 0; j < span; ++j)
                    sum += score[(size_t) (k + j)];
                if (sum > best) { best = sum; from = all.getStart() + step * k; }
            }
        }
        if (length > 0)
            for (size_t i = 0; i < n; ++i)
                if (isOffline[i] && ! instances_[i].source->readOffline(from, length, job.buffers[i]))
                    job.buffers[i].clear();

        for (size_t i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (float v : job.buffers[i])
                peak = std::max(peak, std::abs(v));
            if (peak < 1.0e-4f)
            {
                job.buffers[i].clear();
                silent.push_back(job.captures[i].trackId);
            }
        }
    }
    linkCaptures(job);
    std::lock_guard<std::mutex> lock(analysisMutex_);
    noAudio_ = std::move(silent);
}

std::vector<int> SessionBus::tracksWithoutAudio() const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    return noAudio_;
}

std::vector<std::pair<int, SessionBus::CaptureStatus>> SessionBus::captureStatus() const
{
    std::lock_guard<std::mutex> lock(registryMutex_);
    std::vector<std::pair<int, CaptureStatus>> out;
    for (auto& i : instances_)
        out.emplace_back(i.info.id, i.source != nullptr ? i.source->captureStatus() : CaptureStatus());
    return out;
}

void SessionBus::broadcastParameter(const juce::String& parameterID, float value)
{
    listeners_.call([&](Listener& l) { l.sessionParameterRequested(parameterID, value); });
}

void SessionBus::remeasure(alignpro::SessionAnalysis& a, int trackId) const
{
    std::shared_ptr<Job> last;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        last = lastJob_;
    }
    if (last != nullptr && ! last->captures.empty())
        alignpro::AlignmentEngine(last->settings).evaluate(a, last->captures, trackId);
}

void SessionBus::refreshMeasurements(float amount01)
{
    if (analysing_.load())
        return;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        if (lastJob_ == nullptr || std::abs(lastJob_->settings.correctionAmount - amount01) < 1.0e-4f)
            return;
        lastJob_->settings.correctionAmount = std::clamp(amount01, 0.0f, 1.0f);
    }
    auto a = getAnalysis();
    remeasure(a, -1);
    publish(std::move(a), false);
}

void SessionBus::rebaseGroup(alignpro::SessionAnalysis& a, const alignpro::TrackGroup& g)
{
    double refDelay = 0.0;
    bool refInverted = false;
    for (auto& t : a.tracks)
        if (t.trackId == g.referenceTrackId)
        {
            refDelay    = t.alignment.delaySamples;
            refInverted = t.alignment.polarityInverted;
        }
    for (auto& t : a.tracks)
        if (std::find(g.trackIds.begin(), g.trackIds.end(), t.trackId) != g.trackIds.end())
        {
            t.alignment.delaySamples -= refDelay;
            t.alignment.delayMs = t.alignment.delaySamples * 1000.0 / a.sampleRate;
            t.alignment.polarityInverted = t.alignment.polarityInverted != refInverted;
        }
}

// ---- project save / load -----------------------------------------------------------------------

SessionBus::TrackRecord SessionBus::describeTrack(int trackId) const
{
    TrackRecord r;
    std::lock_guard<std::mutex> lock(analysisMutex_);
    for (auto& t : analysis_.tracks)
        if (t.trackId == trackId)
        {
            r.valid       = true;
            r.alignment   = t.alignment;
            r.sections    = t.correction.sections;
            r.isReference = t.isReference;
            if (t.groupIndex >= 0 && t.groupIndex < (int) analysis_.groups.size())
            {
                const auto& g = analysis_.groups[(size_t) t.groupIndex];
                r.groupUid  = g.uid;
                r.groupName = g.name;
                r.manualReference = (size_t) t.groupIndex < manualReference_.size() && manualReference_[(size_t) t.groupIndex];
            }
        }
    return r;
}

void SessionBus::restoreTrack(int trackId, const TrackRecord& record, double sampleRate)
{
    const std::string name = instanceName(trackId);
    {
        // One lock for the whole merge: hosts may load the instances of a project in parallel.
        std::lock_guard<std::mutex> lock(analysisMutex_);
        auto& a = analysis_;
        manualReference_.resize(a.groups.size(), false);
        const bool known = std::any_of(a.tracks.begin(), a.tracks.end(), [&](auto& t) { return t.trackId == trackId; });
        if (! record.valid && ! known)
            return;
        if (a.tracks.empty() && sampleRate > 0.0)
            a.sampleRate = sampleRate;
        // State re-applied to a running instance (host undo, plug-in A/B): same group, new values.
        bool updated = false;
        for (auto& t : a.tracks)
        {
            const bool grouped = t.groupIndex >= 0 && t.groupIndex < (int) a.groups.size();
            if (t.trackId == trackId && record.valid
                && (grouped ? a.groups[(size_t) t.groupIndex].uid : std::string()) == record.groupUid)
            {
                t.alignment = record.alignment;
                t.alignment.trackId      = trackId;
                t.alignment.delaySamples = t.alignment.delayMs * a.sampleRate / 1000.0;
                t.correction.sections    = record.sections;
                updated = true;
            }
        }
        if (! updated)
            eraseTrack(a, manualReference_, trackId);
        if (record.valid && ! updated)
        {
            alignpro::TrackAnalysis t;
            t.trackId   = trackId;
            t.name      = name;
            t.alignment = record.alignment;
            t.alignment.trackId      = trackId;
            t.alignment.delaySamples = t.alignment.delayMs * a.sampleRate / 1000.0;
            t.correction.trackId  = trackId;
            t.correction.sections = record.sections;
            a.tracks.push_back(std::move(t));
            a.relationMatrix.clear();
            a.correlationBefore.clear();
            a.correlationAfter.clear();
            if (! record.groupUid.empty())
            {
                size_t gi = 0;
                while (gi < a.groups.size() && a.groups[gi].uid != record.groupUid)
                    ++gi;
                if (gi == a.groups.size())
                {
                    alignpro::TrackGroup g;
                    g.uid  = record.groupUid;
                    g.name = record.groupName;
                    a.groups.push_back(g);
                    manualReference_.push_back(false);
                }
                auto& g = a.groups[gi];
                // a copy of a reference track joins the group as an ordinary member
                const bool refTaken = std::find(g.trackIds.begin(), g.trackIds.end(), g.referenceTrackId) != g.trackIds.end();
                g.trackIds.push_back(trackId);
                if (record.isReference && ! refTaken)
                {
                    g.referenceTrackId   = trackId;
                    manualReference_[gi] = record.manualReference;
                }
            }
        }
        recomputeDerived(a);
        status_ = a.tracks.empty() ? juce::String() : juce::String("Alignment complete");
        ++version_;
    }
    notifyAnalysisChanged();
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
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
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

    rebaseGroup(a, g);
    // Publish the re-based estimate immediately, then refine with a real re-analysis.
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

void SessionBus::moveTrackToGroup(int trackId, int groupIdx)
{
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    if (groupIdx < kNewGroup || groupIdx >= (int) a.groups.size())
        return;
    pushUndo(groupIdx == kNewGroup ? juce::String("move to new group") : "move to group " + juce::String(groupIdx + 1));
    if (groupIdx == kNewGroup)
    {
        alignpro::TrackGroup g;
        g.name = "Group " + std::to_string(a.groups.size() + 1);
        a.groups.push_back(g);
        groupIdx = (int) a.groups.size() - 1;
    }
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
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    pushUndo("remove from group");
    for (auto& g : a.groups)
        g.trackIds.erase(std::remove(g.trackIds.begin(), g.trackIds.end(), trackId), g.trackIds.end());
    for (auto& g : a.groups)
        if (std::find(g.trackIds.begin(), g.trackIds.end(), g.referenceTrackId) == g.trackIds.end())
            g.referenceTrackId = g.trackIds.empty() ? -1 : g.trackIds.front();
    neutralise(a, { trackId });
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

int SessionBus::addGroup()
{
    if (analysing_.load())
        return -1;   // the running analysis would overwrite the edit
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
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    auto flags = manualReferenceFlags();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
    pushUndo("remove group " + juce::String(groupIdx + 1));
    neutralise(a, a.groups[(size_t) groupIdx].trackIds);
    a.groups.erase(a.groups.begin() + groupIdx);
    flags.resize(a.groups.size() + 1, false);
    flags.erase(flags.begin() + groupIdx);
    const auto groups = a.groups;
    publish(std::move(a), false, &flags);
    reanalyseWithGroups(groups);
}

void SessionBus::renameGroup(int groupIdx, const std::string& name)
{
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size() || name.empty())
        return;
    pushUndo("group rename");
    a.groups[(size_t) groupIdx].name = name;
    publish(std::move(a), false);
}

void SessionBus::setDelayOverride(int trackId, double ms)
{
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    pushUndo("delay override");
    for (auto& t : a.tracks)
        if (t.trackId == trackId)
        {
            t.alignment.delayMs = ms;
            t.alignment.delaySamples = ms * a.sampleRate / 1000.0;
        }
    remeasure(a, trackId);
    publish(std::move(a), false);
}

void SessionBus::setPolarityOverride(int trackId, bool inverted)
{
    if (analysing_.load())
        return;   // the running analysis would overwrite the edit
    auto a = getAnalysis();
    pushUndo("polarity change");
    for (auto& t : a.tracks)
        if (t.trackId == trackId)
            t.alignment.polarityInverted = inverted;
    remeasure(a, trackId);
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
