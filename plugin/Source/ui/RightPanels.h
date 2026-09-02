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
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void nudge(double direction);
    void commitText();
    double currentMs() const;
    UiState& state_;
    juce::Label trackLabel_;
    juce::Label valueBox_;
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
private:
    juce::ParameterAttachment attachment_;
    SegmentToggle toggle_ { "Before", "After" };
    IconButton icon_ { IconButton::Icon::Sliders };
};

class StatusBar final : public juce::Component {
public:
    explicit StatusBar(juce::RangedAudioParameter& bypassParam);
    void resized() override;
    void paint(juce::Graphics&) override;
    void setStatus(juce::String line1, juce::String line2, bool ok);
private:
    juce::ParameterAttachment attachment_;
    juce::TextButton bypass_ { "BYPASS" };
    juce::String line1_ { "Ready" }, line2_ { "Press ALIGN ALL to analyse the session" };
    bool ok_ = false;
};

} // namespace alignpro_plugin
