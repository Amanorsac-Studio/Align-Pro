// Right column panels: Phase Correction (amount gauge + Auto/Manual), Delay Override,
// Reference Track, Polarity, Listen before/after. Bottom bar: status line + BYPASS.
#pragma once
#include "AmountGauge.h"
#include "HeaderBar.h"
#include "Theme.h"
#include <functional>

namespace alignpro_plugin {

class SegmentToggle final : public juce::Component {
public:
    SegmentToggle(juce::String left, juce::String right);
    void resized() override;
    void paint(juce::Graphics&) override;
    void setRightSelected(bool right, juce::NotificationType notify = juce::dontSendNotification);
    bool isRightSelected() const { return right_.getToggleState(); }
    void setTooltips(const juce::String& left, const juce::String& right);
    std::function<void(bool rightSelected)> onChange;
private:
    juce::TextButton left_, right_;
};

class ControlPanel final : public PanelComponent {
public:
    explicit ControlPanel(juce::RangedAudioParameter& amountParam);
    void resized() override;
    AmountGauge gauge;
    SegmentToggle modeToggle { "Auto", "Manual" };
};

class DelayOverridePanel final : public PanelComponent {
public:
    explicit DelayOverridePanel(UiState& state);
    void resized() override;
    void refresh();
    std::function<void(int trackId, double ms)> onDelayChanged;
    /// Single click on the value box: the override was reset to 0 ms (for feedback).
    std::function<void()> onDelayReset;
private:
    /// Value box: single click = reset to 0 ms, double-click = type a value.
    class ClickLabel final : public juce::Label, private juce::Timer {
    public:
        std::function<void()> onSingleClick;
        void mouseUp(const juce::MouseEvent& e) override
        {
            juce::Label::mouseUp(e);
            // wait for a possible second click before treating it as a reset
            if (isEnabled() && ! isBeingEdited() && e.mouseWasClicked() && e.getNumberOfClicks() == 1)
                startTimer(260);
        }
        void mouseDoubleClick(const juce::MouseEvent& e) override
        {
            stopTimer();
            juce::Label::mouseDoubleClick(e);
        }
    private:
        void timerCallback() override
        {
            stopTimer();
            if (! isBeingEdited() && onSingleClick)
                onSingleClick();
        }
    };
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void nudge(double direction);
    void commitText();
    double currentMs() const;
    UiState& state_;
    juce::Label trackLabel_;
    ClickLabel valueBox_;
    IconButton down_ { IconButton::Icon::ChevronLeft };
    IconButton up_ { IconButton::Icon::ChevronRight };
    juce::ComboBox units_;
    juce::TextButton linkButton_;
};

class ReferenceTrackPanel final : public PanelComponent {
public:
    explicit ReferenceTrackPanel(const UiState& state);
    void resized() override;
    void refresh();
    std::function<void(int groupIdx, int trackId)> onReferenceChosen;
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    const UiState& state_;
    juce::ComboBox combo_;
    std::vector<int> ids_;
    juce::String caption_;
};

class PolarityPanel final : public PanelComponent {
public:
    explicit PolarityPanel(const UiState& state);
    void resized() override;
    void refresh();
    std::function<void(int trackId, bool inverted)> onToggled;
private:
    class PolarityButton final : public juce::Button {
    public:
        PolarityButton() : juce::Button("Invert Polarity") {}
        void paintButton(juce::Graphics&, bool, bool) override;
    };
    const UiState& state_;
    PolarityButton button_;
};

class ListenPanel final : public juce::Component {
public:
    explicit ListenPanel(juce::RangedAudioParameter& listenBeforeParam);
    void resized() override;
    void paint(juce::Graphics&) override;
    /// User clicked Before / After (not fired for host automation).
    std::function<void(bool before)> onListenChanged;
private:
    juce::ParameterAttachment attachment_;
    SegmentToggle toggle_ { "Before", "After" };
    IconButton icon_ { IconButton::Icon::Sliders };
};

class StatusBar final : public juce::Component, private juce::Timer {
public:
    explicit StatusBar(juce::RangedAudioParameter& bypassParam);
    void resized() override;
    void paint(juce::Graphics&) override;
    void setStatus(juce::String line1, juce::String line2, bool ok);
    /// While analysing the status icon becomes a spinning ring.
    void setAnalysing(bool analysing);
    /// User clicked BYPASS (not fired for host automation).
    std::function<void(bool bypassed)> onBypassChanged;
private:
    void timerCallback() override;
    juce::ParameterAttachment attachment_;
    juce::TextButton bypass_ { "BYPASS" };
    juce::String line1_ { "Ready" }, line2_ { "Press ALIGN ALL to analyse the session" };
    bool ok_ = false;
    bool analysing_ = false;
    float spin_ = 0.0f;
};

/// Small transient message at the bottom centre of the editor ("Reference: Kick In").
/// Shown for ~1.5 s, then fades out.
class Toast final : public juce::Component, private juce::Timer {
public:
    Toast();
    void show(const juce::String& text);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    juce::String text_;
    juce::uint32 shownAt_ = 0;
    float alpha_ = 0.0f;
};

} // namespace alignpro_plugin
