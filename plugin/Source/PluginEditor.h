// AlignPro editor. The default view answers three questions: which mics belong together, did it
// work, how does it sound before / after. Everything else sits behind the Advanced toggle, which
// is remembered on this computer. Designed on a fixed 1280 x 800 canvas (`content_`)
// that is scaled with an AffineTransform so the whole interface resizes proportionally with a
// fixed aspect ratio. Reads only the SessionBus SessionAnalysis + APVTS - never DSP objects.
#pragma once
#include "PluginProcessor.h"
#include "ui/AlignProLookAndFeel.h"
#include "ui/HeaderBar.h"
#include "ui/LicenseGate.h"
#include "ui/MatrixView.h"
#include "ui/PhaseCorrectionView.h"
#include "ui/RightPanels.h"
#include "ui/Theme.h"
#include "ui/TrackGroupsPanel.h"
#include "ui/WaveformAlignmentView.h"

namespace alignpro_plugin {

class AlignProEditor final : public juce::AudioProcessorEditor,
                             private SessionBus::Listener,
                             private juce::Timer
{
public:
    explicit AlignProEditor(AlignProProcessor&);
    ~AlignProEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;   ///< Ctrl+Z = undo
    void mouseDown(const juce::MouseEvent&) override;  ///< takes keyboard focus for the shortcut

    /// Fills the SessionBus with the hand-written demo analysis.
    void loadDemoAnalysis();
    /// Renders the editor to a PNG file (used by the ALIGNPRO_SCREENSHOT self-check).
    bool saveSnapshot(const juce::File& pngFile);

private:
    class AlignAllButton final : public juce::Button {
    public:
        AlignAllButton() : juce::Button("ALIGN ALL") {}
        void paintButton(juce::Graphics&, bool, bool) override;
    };

    enum CentreView { kWaveforms = 0, kPhase = 1, kMatrix = 2 };

    void sessionAnalysisChanged() override;
    void sessionSettingsChanged() override;
    void timerCallback() override;
    /// Swaps the whole editor between the license gate and the normal UI. Checked every timer
    /// tick (cheap: one atomic read via isLicensed()) so activating - or an expiring offline
    /// grace window - takes effect without the plugin window needing to be reopened.
    void updateLicenseGateVisibility();
    /// "Manage license..." from the settings menu: shows the gate (with a Close button) even
    /// though this device is already licensed, so the key/deactivation are reachable at any time.
    void showLicenseGateManually();
    void pullAnalysis();
    void pullInstances();
    void selectTrack(int trackId, int groupIdx);
    void refreshAll();
    void showSettingsMenu();
    void setAdvanced(bool on);
    /// Clicked ALIGN ALL: starts the analysis or says what is missing.
    void alignAll();
    /// Pushes this instance's amount to the session and re-measures the result with it.
    void applyAmountToSession();
    /// True (with a message) while an analysis runs: edits made now would be lost.
    bool busy();
    static std::unique_ptr<juce::PropertiesFile> preferences();
    void promptSavePreset();
    void promptRenameThisTrack();
    void renameTrack(int trackId, const juce::String& name);
    void updateStatus();
    void updateResult(bool analysing);
    void showHelp();
    void undo();
    void toast(const juce::String& text) { toast_.show(text); }
    void showCentreView(int idx);
    void layoutContent();
    void startScreenshotSelfCheck(const juce::File& target);

    AlignProProcessor& processor_;
    AlignProLookAndFeel lookAndFeel_;
    UiState state_;
    int lastVersion_ = -1;
    bool wasAnalysing_ = false;
    bool rememberUi_ = true;        ///< off for screenshot runs

    juce::Component content_;
    HeaderBar header_;
    ResultPanel result_;
    TrackGroupsPanel trackGroups_ { state_ };
    AlignAllButton alignAll_;
    ViewTabs viewTabs_ { { "WAVEFORMS", "PHASE", "MATRIX" } };
    WaveformAlignmentView waveform_ { state_ };
    PhaseCorrectionView phase_ { state_ };
    MatrixView matrix_ { state_ };
    ComparePanel compare_;
    InspectorPanel inspector_ { state_ };
    ControlPanel control_;
    Toast toast_;
    juce::TooltipWindow tooltips_ { &content_, 500 };
    LicenseGate licenseGate_;
    bool wasLicensed_ = false;
    bool manualGateOpen_ = false;   ///< "Manage license..." is showing the gate; ignore the auto-toggle

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProEditor)
};

} // namespace alignpro_plugin
