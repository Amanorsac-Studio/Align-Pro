// SessionBus - process-wide coordinator for the per-track plugin instances (ARCHITECTURE.md, D1).
//
// Instances register with a unique id, the host track name and their sample rate, plus a
// snapshot function that copies their capture ring into a vector (called OFF the audio thread).
// requestAlignAll() gathers every capture, runs alignpro::AlignmentEngine on a background
// thread and publishes the SessionAnalysis behind a mutex + version counter. Listeners are
// notified on the message thread. Manual overrides edit the stored analysis and re-notify.
//
// Track names: the bus is the source of truth. A name typed by the user (setInstanceName with
// byUser = true) wins over any later host-provided name; the owning processor persists it.
// Stale tracks: when an instance unregisters it is dropped from the analysis and every group,
// empty groups are deleted and the whole analysis is cleared when the last instance leaves.
//
// Never touched from the audio thread: each PluginProcessor picks up its own result on the
// message thread and pushes POD values to its audio thread through atomics.
//
// Lifetime (docs/STABILITY.md): the singleton is a leaked heap object that is never destroyed,
// so no static destructor can run after the host has torn down the MessageManager, and the
// `this` captured by the deferred notifications stays valid forever. The analysis thread is
// stopped when the last instance unregisters. Listeners must remove themselves before they die
// (AlignProProcessor / AlignProEditor do so in their destructors); the listener list is lock-
// protected because hosts may construct processors on a non-message thread.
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
        bool        userNamed = false;   ///< the user typed this name; host names no longer replace it
        /// Where the current name came from: "default" ("Track N"), "host" (VST3/AU track info),
        /// "ara" (ARA region sequence / playback region / audio source name) or "user" (typed).
        std::string nameSource { "default" };
        double      sampleRate = 48000.0;
    };

    static SessionBus& get();

    // ---- instance registry (message thread / constructor) -----------------------------------
    int  registerInstance(SnapshotFn snapshot, double sampleRate);
    void unregisterInstance(int id);
    /// byUser = true: rename typed in the UI (sticky). byUser = false: host-provided name,
    /// ignored when the user already named the track. `source` tags InstanceInfo::nameSource
    /// ("ara", "host"...); empty = "user" when byUser, else "host".
    void setInstanceName(int id, const std::string& name, bool byUser, const std::string& source = {});
    std::string instanceName(int id) const;
    bool isUserNamed(int id) const;
    std::string nameSource(int id) const;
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
    /// Clears the analysis, every group, the manual-reference flags and the kept captures.
    void resetSession();

    // ---- manual overrides ------------------------------------------------------------------
    void setReference(int groupIdx, int trackId);
    /// True when the user chose the reference of this group (setReference); cleared by a fresh
    /// ALIGN ALL. One flag per group, in SessionAnalysis::groups order.
    std::vector<bool> manualReferenceFlags() const;
    void moveTrackToGroup(int trackId, int groupIdx);
    void removeTrackFromGroups(int trackId);
    int  addGroup();
    void removeGroup(int groupIdx);
    void renameGroup(int groupIdx, const std::string& name);
    void setDelayOverride(int trackId, double ms);
    void setPolarityOverride(int trackId, bool inverted);

    // ---- undo history ----------------------------------------------------------------------
    /// Every manual action above (and a user rename) pushes a snapshot of the analysis, the
    /// manual-reference flags and the track names before it changes anything. Up to 30 kept.
    static constexpr int kMaxUndo = 30;
    bool canUndo() const;
    /// Label of the action undo() would revert ("reference change", "delay override"...), or empty.
    juce::String undoLabel() const;
    /// Restores the previous snapshot and republishes it. Returns the label of the undone action,
    /// or an empty string when nothing was undone (empty history or an analysis is running).
    juce::String undo();
    void clearUndoHistory();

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
    /// Waits for a running analysis and stops the thread (last instance gone / host shutdown).
    void stopAnalysisThread();
    /// Posts `fn` to the message thread if a MessageManager exists (drops it otherwise, e.g.
    /// during host shutdown or a headless setStateInformation before the GUI is up).
    static void postToMessageThread(std::function<void()> fn);
    /// Stores `analysis` (+ the manual-reference flags when given, else the stored ones are kept
    /// and resized to the new group count) and notifies.
    void publish(alignpro::SessionAnalysis analysis, bool fromAnalysis, const std::vector<bool>* flags = nullptr);
    void notifyAnalysisChanged();
    void notifySettingsChanged();
    void recomputeDerived(alignpro::SessionAnalysis& a) const;
    /// Removes a track from `a` (tracks, groups, matrices), deletes groups left empty and keeps
    /// `flags` (one per group) in step.
    static void eraseTrack(alignpro::SessionAnalysis& a, std::vector<bool>& flags, int trackId);
    /// True when every track of every group has a capture in the last job.
    bool canReanalyse(const std::vector<alignpro::TrackGroup>& groups) const;

    struct Instance {
        InstanceInfo info;
        SnapshotFn   snapshot;
    };

    mutable std::mutex     registryMutex_;
    std::vector<Instance>  instances_;
    int                    nextId_ = 1;

    mutable std::mutex        analysisMutex_;
    alignpro::SessionAnalysis analysis_;
    std::vector<bool>         manualReference_;   ///< guarded by analysisMutex_, groups order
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
    mutable std::mutex   lastJobMutex_;

    /// Re-run the engine on the last captures with the given groups (background thread).
    /// Returns false if no captures exist or an analysis is already running.
    bool reanalyseWithGroups(const std::vector<alignpro::TrackGroup>& groups);

    struct NameRecord {
        int id = -1;
        std::string name, source;
        bool userNamed = false;
    };
    struct Snapshot {
        juce::String label;
        alignpro::SessionAnalysis analysis;
        std::vector<bool> flags;
        std::vector<NameRecord> names;
    };
    /// Message thread: records the current state under `label` before a manual action.
    void pushUndo(const juce::String& label);
    mutable std::mutex     undoMutex_;
    std::vector<Snapshot>  undo_;

    std::atomic<float> amount_ { 0.8f };
    std::atomic<bool>  bypass_ { false };
    std::atomic<bool>  listenBefore_ { false };

    /// Lock-protected: processors may register / unregister from a non-message thread while
    /// the message thread is dispatching a notification.
    juce::ListenerList<Listener, juce::Array<Listener*, juce::CriticalSection>> listeners_;

    JUCE_DECLARE_NON_COPYABLE(SessionBus)
};

} // namespace alignpro_plugin
