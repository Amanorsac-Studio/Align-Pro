// AlignPro editor (docs/UI_BRIEF.md). Designed on a fixed 1536 x 1024 canvas (`content_`)
// that is scaled with an AffineTransform so the whole interface resizes proportionally with a
// fixed aspect ratio. Reads only the SessionBus SessionAnalysis + APVTS - never DSP objects.
#pragma once
#include "PluginProcessor.h"
#include "ui/AlignProLookAndFeel.h"
#include "ui/CorrelationBar.h"
#include "ui/GlobalCorrelationPanel.h"
#include "ui/HeaderBar.h"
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

    void sessionAnalysisChanged() override;
    void sessionSettingsChanged() override;
    void timerCallback() override;
    void pullAnalysis();
    void selectTrack(int trackId, int groupIdx);
    void refreshAll();
    void refreshPresetBox();
    void showSettingsMenu();
    void showPresetsMenu();
    void promptSavePreset();
    void updateStatus();
    void layoutContent();
    void startScreenshotSelfCheck(const juce::File& target);

    AlignProProcessor& processor_;
    AlignProLookAndFeel lookAndFeel_;
    UiState state_;
    int lastVersion_ = -1;

    juce::Component content_;
    HeaderBar header_;
    ModeTabs modeTabs_;
    GlobalCorrelationPanel globalCorrelation_ { state_ };
    TrackGroupsPanel trackGroups_ { state_ };
    AlignAllButton alignAll_;
    WaveformAlignmentView waveform_ { state_ };
    PhaseCorrectionView phase_ { state_ };
    CorrelationBar correlation_ { state_ };
    StatusBar statusBar_;
    ControlPanel control_;
    DelayOverridePanel delayOverride_ { state_ };
    ReferenceTrackPanel reference_ { state_ };
    PolarityPanel polarity_ { state_ };
    ListenPanel listen_;
    juce::TooltipWindow tooltips_ { &content_, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProEditor)
};

} // namespace alignpro_plugin
