// AlignPro editor (docs/UI_BRIEF.md). Designed on a fixed 1536 x 1024 canvas (`content_`)
// that is scaled with an AffineTransform so the whole interface resizes proportionally with a
// fixed aspect ratio. Reads only the SessionBus SessionAnalysis + APVTS - never DSP objects.
#pragma once
#include "PluginProcessor.h"
#include "ui/AlignProLookAndFeel.h"
#include "ui/CorrelationBar.h"
#include "ui/GlobalCorrelationPanel.h"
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
    void refreshPresetBox();
    void showSettingsMenu();
    void showPresetsMenu();
    void promptSavePreset();
    void promptRenameThisTrack();
    void renameTrack(int trackId, const juce::String& name);
    void updateStatus();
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
    int ticks_ = 0;
    bool wasAnalysing_ = false;

    juce::Component content_;
    HeaderBar header_;
    ModeTabs modeTabs_;
    GlobalCorrelationPanel globalCorrelation_ { state_ };
    TrackGroupsPanel trackGroups_ { state_ };
    AlignAllButton alignAll_;
    ViewTabs viewTabs_ { { "WAVEFORMS", "PHASE", "MATRIX" } };
    WaveformAlignmentView waveform_ { state_ };
    PhaseCorrectionView phase_ { state_ };
    MatrixView matrix_ { state_ };
    CorrelationBar correlation_ { state_ };
    StatusBar statusBar_;
    ControlPanel control_;
    DelayOverridePanel delayOverride_ { state_ };
    ReferenceTrackPanel reference_ { state_ };
    PolarityPanel polarity_ { state_ };
    ListenPanel listen_;
    Toast toast_;
    juce::TooltipWindow tooltips_ { &content_, 500 };
    LicenseGate licenseGate_;
    bool wasLicensed_ = false;
    bool manualGateOpen_ = false;   ///< "Manage license..." is showing the gate; ignore the auto-toggle

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProEditor)
};

} // namespace alignpro_plugin
