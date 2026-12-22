// 270-degree arc gauge bound to the "amount" parameter (0..100 %). Drag vertically to change.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace alignpro_plugin {

class AmountGauge final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit AmountGauge(juce::RangedAudioParameter& param);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    /// The user finished a change (percent).
    std::function<void(float percent)> onCommitted;
    void setValue(float percent);   ///< display only, called by the attachment
private:
    juce::RangedAudioParameter& param_;
    juce::ParameterAttachment attachment_;
    float value_ = 80.0f;
    float dragStartValue_ = 0.0f;
};

} // namespace alignpro_plugin
