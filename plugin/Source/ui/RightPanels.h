// Result panel (plain-language outcome + session phase match), Compare bar (Before / After for the
// whole session), and the Advanced column: selected-track inspector and phase correction amount.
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
    void setRightSelected(bool right);
    void setTooltips(const juce::String& left, const juce::String& right);
    std::function<void(bool rightSelected)> onChange;
private:
    juce::TextButton left_, right_;
};

/// "3 mics aligned" + one line of advice on the left, session phase match before -> after on the
/// right. Before the first analysis it says what to do next.
class ResultPanel final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    enum class Icon { Idle, Ready, Busy, Good, Warning };
    struct Content {
        Icon icon = Icon::Idle;
        juce::String headline, detail;
        float progress = -1.0f;      ///< 0..1 draws a progress line, < 0 none
        bool  hasNumbers = false;
        float before = 0.0f, after = 0.0f;
        bool operator==(const Content& o) const
        {
            return icon == o.icon && headline == o.headline && detail == o.detail && progress == o.progress
                && hasNumbers == o.hasNumbers && before == o.before && after == o.after;
        }
    };
    ResultPanel();
    void setContent(Content c);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    Content content_;
    float spin_ = 0.0f;
};

/// Before / After for every track of the session at once.
class ComparePanel final : public juce::Component {
public:
    ComparePanel();
    void resized() override;
    void paint(juce::Graphics&) override;
    void setState(bool before, bool available);
    std::function<void(bool before)> onListenChanged;
private:
    SegmentToggle toggle_ { "Before", "After" };
    bool before_ = false, available_ = false;
};

/// Advanced: amount of spectral phase correction.
class ControlPanel final : public PanelComponent {
public:
    explicit ControlPanel(juce::RangedAudioParameter& amountParam);
    void resized() override;
    AmountGauge gauge;
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
};

/// Advanced: everything that can be set by hand for the selected mic.
class InspectorPanel final : public PanelComponent {
public:
    explicit InspectorPanel(UiState& state);
    void resized() override;
    void refresh();
    std::function<void(int trackId, double ms)> onDelayChanged;
    std::function<void(int trackId, bool inverted)> onPolarityToggled;
    std::function<void(int groupIdx, int trackId)> onSetReference;
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void nudge(double direction);
    void commitText();
    bool editable() const;
    double sampleRate() const { return state_.analysis.sampleRate > 0.0 ? state_.analysis.sampleRate : 48000.0; }
    UiState& state_;
    juce::Label valueBox_;
    IconButton down_ { IconButton::Icon::ChevronLeft };
    IconButton up_ { IconButton::Icon::ChevronRight };
    juce::TextButton units_ { "ms" }, polarity_ { "Polarity: normal" }, reference_ { "Set as reference" };
};

/// Small transient message above the bottom row ("Reference: Kick In").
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
