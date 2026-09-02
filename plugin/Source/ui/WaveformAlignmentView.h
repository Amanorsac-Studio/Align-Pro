// WAVEFORM ALIGNMENT panel: one lane per track of the selected group, before (grey) and
// after (cyan) excerpts centred on the time-0 hairline, time axis -2..+2 ms.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class WaveformAlignmentView final : public PanelComponent {
public:
    explicit WaveformAlignmentView(const UiState& state) : PanelComponent("Waveform Alignment"), state_(state) {}
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void paintTitleExtras(juce::Graphics&, juce::Rectangle<int>) override;
    const UiState& state_;
};

/// Draws the "— BEFORE  — AFTER" legend right-aligned in the given row.
void drawBeforeAfterLegend(juce::Graphics& g, juce::Rectangle<int> row);
/// Draws a mono excerpt as a polyline spanning `area` horizontally (centre = 0 amplitude).
void drawWaveform(juce::Graphics& g, const std::vector<float>& samples, juce::Rectangle<float> area,
                  juce::Colour colour, float thickness, float gain);

} // namespace alignpro_plugin
