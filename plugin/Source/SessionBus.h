// SessionBus - process-wide coordinator for the per-track plugin instances (ARCHITECTURE.md, D1).
//
// Instances register with a unique id, the host track name and their sample rate, plus a
// snapshot function that copies their capture ring into a vector (called OFF the audio thread).
// requestAlignAll() gathers every capture, runs alignpro::AlignmentEngine on a background
// thread and publishes the SessionAnalysis behind a mutex + version counter. Listeners are
// notified on the message thread. Manual overrides edit the stored analysis and re-notify.
//
// Never touched from the audio thread: each PluginProcessor picks up its own result on the
// message thread and pushes POD values to its audio thread through atomics.
#pragma once
#include <alignpro/Engine.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace alignpro_plugin {

class SessionBus : private juce::Thread {
public:
    using SnapshotFn = std::function<void(std::vector<float>& out)>;

    /// Longest capture an instance may hand to the analysis (the ARA path reads region content
    /// up to this length; the live capture ring is AlignProProcessor::kCaptureSeconds).
    static constexpr double kMaxCaptureSeconds = 30.0;

    struct Listener {
        virtual ~Listener() = default;
        /// The stored SessionAnalysis changed (new analysis or manual override). Message thread.
        virtual void sessionAnalysisChanged() = 0;
        /// Global amount / bypass / listen flags or the instance list changed. Message thread.
        virtual void sessionSettingsChanged() {}
    };

    struct InstanceInfo {
        int         id = -1;
        std::string name;
        double      sampleRate = 48000.0;
    };

    static SessionBus& get();

    // ---- instance registry (message thread / constructor) -----------------------------------
    int  registerInstance(SnapshotFn snapshot, double sampleRate);
    void unregisterInstance(int id);
    void setInstanceName(int id, const std::string& name);
    void setInstanceSampleRate(int id, double sampleRate);
    std::vector<InstanceInfo> instances() const;

    // ---- analysis --------------------------------------------------------------------------
    /// Gather captures (calls every snapshot fn on the calling thread), then analyse on the
    /// background thread. Returns false if an analysis is already running.
    bool requestAlignAll(const alignpro::EngineSettings& settings);
    bool isAnalysing() const { return analysing_.load(); }

    alignpro::SessionAnalysis getAnalysis() const;
    /// Copy of the analysis of a single track, if present.
    bool getTrackAnalysis(int trackId, alignpro::TrackAnalysis& out) const;
    int  version() const { return version_.load(); }
    /// Replace the whole analysis (demo data, state restore). Notifies.
    void setAnalysis(alignpro::SessionAnalysis analysis);
    void clearAnalysis();

    // ---- manual overrides ------------------------------------------------------------------
    void setReference(int groupIdx, int trackId);
    void moveTrackToGroup(int trackId, int groupIdx);
    int  addGroup();
    void setDelayOverride(int trackId, double ms);
    void setPolarityOverride(int trackId, bool inverted);

    // ---- global settings -------------------------------------------------------------------
    void  setAmount(float amount01);
    float amount() const { return amount_.load(); }
    void  setBypass(bool b);
    bool  bypass() const { return bypass_.load(); }
    void  setListenBefore(bool b);
    bool  listenBefore() const { return listenBefore_.load(); }

    // ---- listeners (message thread only) ----------------------------------------------------
    void addListener(Listener* l)    { listeners_.add(l); }
    void removeListener(Listener* l) { listeners_.remove(l); }

    juce::String statusText() const;

private:
    SessionBus();
    ~SessionBus() override;
    void run() override;
    void publish(alignpro::SessionAnalysis analysis, bool fromAnalysis);
    void notifyAnalysisChanged();
    void notifySettingsChanged();
    void recomputeDerived(alignpro::SessionAnalysis& a) const;

    struct Instance {
        InstanceInfo info;
        SnapshotFn   snapshot;
    };

    mutable std::mutex     registryMutex_;
    std::vector<Instance>  instances_;
    int                    nextId_ = 1;

    mutable std::mutex        analysisMutex_;
    alignpro::SessionAnalysis analysis_;
    std::atomic<int>          version_ { 0 };
    std::atomic<bool>         analysing_ { false };
    juce::String              status_;

    // job data handed to the thread
    struct Job {
        std::vector<std::vector<float>> buffers;
        std::vector<alignpro::TrackCapture> captures;
        alignpro::EngineSettings settings;
        /// When non-empty the engine runs analyzeWithGroups() (manual override re-analysis).
        std::vector<alignpro::TrackGroup> groups;
    };
    std::unique_ptr<Job> job_;
    /// Captures + settings of the last completed analysis, kept so manual regrouping can be
    /// re-analysed without a new capture pass.
    std::shared_ptr<Job> lastJob_;
    std::mutex           lastJobMutex_;

    /// Re-run the engine on the last captures with the given groups (background thread).
    /// Returns false if no captures exist or an analysis is already running.
    bool reanalyseWithGroups(const std::vector<alignpro::TrackGroup>& groups);

    std::atomic<float> amount_ { 0.8f };
    std::atomic<bool>  bypass_ { false };
    std::atomic<bool>  listenBefore_ { false };

    juce::ListenerList<Listener> listeners_;

    JUCE_DECLARE_NON_COPYABLE(SessionBus)
};

} // namespace alignpro_plugin
