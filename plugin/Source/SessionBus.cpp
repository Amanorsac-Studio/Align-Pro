#include "SessionBus.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

SessionBus& SessionBus::get()
{
    static SessionBus bus;
    return bus;
}

SessionBus::SessionBus() : juce::Thread("AlignPro Analysis") {}

SessionBus::~SessionBus() { stopThread(5000); }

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
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                        [id](const Instance& i) { return i.info.id == id; }),
                         instances_.end());
    }
    notifySettingsChanged();
}

void SessionBus::setInstanceName(int id, const std::string& name)
{
    {
        std::lock_guard<std::mutex> lock(registryMutex_);
        for (auto& i : instances_)
            if (i.info.id == id)
                i.info.name = name;
    }
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        for (auto& t : analysis_.tracks)
            if (t.trackId == id)
                t.name = name;
    }
    notifySettingsChanged();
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
        status_ = "Analysing " + juce::String((int) job->captures.size()) + " track(s)...";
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
    alignpro::AlignmentEngine engine(job_->settings);
    alignpro::SessionAnalysis result = job_->groups.empty() ? engine.analyze(job_->captures)
                                                            : engine.analyzeWithGroups(job_->captures, job_->groups);
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        lastJob_ = std::shared_ptr<Job>(std::move(job_));
        lastJob_->groups.clear();
    }
    if (threadShouldExit())
    {
        analysing_.store(false);
        return;
    }
    publish(std::move(result), true);
    analysing_.store(false);
    notifySettingsChanged();
}

bool SessionBus::reanalyseWithGroups(const std::vector<alignpro::TrackGroup>& groups)
{
    std::shared_ptr<Job> last;
    {
        std::lock_guard<std::mutex> lock(lastJobMutex_);
        last = lastJob_;
    }
    if (last == nullptr || last->captures.empty())
        return false;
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

void SessionBus::publish(alignpro::SessionAnalysis analysis, bool fromAnalysis)
{
    recomputeDerived(analysis);
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        analysis_ = std::move(analysis);
        if (fromAnalysis)
        {
            const int groups = (int) analysis_.groups.size();
            status_ = analysis_.tracks.empty() ? juce::String("No captures yet - play audio, then ALIGN ALL")
                    : groups == 0             ? juce::String("Analysis complete / no groups found")
                                              : juce::String("Alignment complete / All groups aligned");
        }
        ++version_;
    }
    notifyAnalysisChanged();
}

void SessionBus::notifyAnalysisChanged()
{
    juce::MessageManager::callAsync([this] { listeners_.call([](Listener& l) { l.sessionAnalysisChanged(); }); });
}

void SessionBus::notifySettingsChanged()
{
    juce::MessageManager::callAsync([this] { listeners_.call([](Listener& l) { l.sessionSettingsChanged(); }); });
}

alignpro::SessionAnalysis SessionBus::getAnalysis() const
{
    std::lock_guard<std::mutex> lock(analysisMutex_);
    return analysis_;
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
    publish(std::move(analysis), false);
}

void SessionBus::clearAnalysis()
{
    {
        std::lock_guard<std::mutex> lock(analysisMutex_);
        status_ = {};
    }
    publish({}, false);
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
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
    auto& g = a.groups[(size_t) groupIdx];
    if (std::find(g.trackIds.begin(), g.trackIds.end(), trackId) == g.trackIds.end())
        return;
    g.referenceTrackId = trackId;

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
    publish(std::move(a), false);
    reanalyseWithGroups(groups);
}

void SessionBus::moveTrackToGroup(int trackId, int groupIdx)
{
    auto a = getAnalysis();
    if (groupIdx < 0 || groupIdx >= (int) a.groups.size())
        return;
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
    publish(std::move(a), false);
    reanalyseWithGroups(groups);
}

int SessionBus::addGroup()
{
    auto a = getAnalysis();
    alignpro::TrackGroup g;
    g.name = "Group " + std::to_string(a.groups.size() + 1);
    a.groups.push_back(g);
    const int idx = (int) a.groups.size() - 1;
    publish(std::move(a), false);
    return idx;
}

void SessionBus::setDelayOverride(int trackId, double ms)
{
    auto a = getAnalysis();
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
