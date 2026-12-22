// WAVEFORM ALIGNMENT panel: one lane per track of the selected group. Each lane is a DAW-style
// filled min/max envelope of the 40 ms excerpt around the reference's transient (time 0 =
// SessionAnalysis::waveformCentreIndex): before in grey, after in cyan on top, normalised per
// lane. Zoom toggle x1 (+/-20 ms) / x4 (+/-5 ms) around time 0.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class WaveformAlignmentView final : public PanelComponent {
public:
    explicit WaveformAlignmentView(const UiState& state);
    void resized() override;
    /// Call when the UiState changed.
    void refresh();
    void setZoomed(bool z);
    bool isZoomed() const { return zoomed_; }
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void paintTitleExtras(juce::Graphics&, juce::Rectangle<int>) override;
    /// First-run guidance: insert, play (not needed with ARA), align.
    void paintSteps(juce::Graphics&, juce::Rectangle<int>);
    const UiState& state_;
    juce::TextButton zoom1_ { "x1" }, zoom4_ { "x4" };
    bool zoomed_ = false;
};

/// Draws the "— BEFORE  — AFTER" legend right-aligned in the given row.
void drawBeforeAfterLegend(juce::Graphics& g, juce::Rectangle<int> row);

/// Draws `samples` as a filled waveform spanning `area`: sample `centreIndex` sits at the
/// horizontal centre, the visible window is +/- windowMs. Per pixel column the min/max of the
/// covered samples is filled (envelope); when there are fewer samples than pixels the
/// interpolated curve is filled to the centre line and stroked.
void drawWaveformEnvelope(juce::Graphics& g, const std::vector<float>& samples, int centreIndex, double sampleRate,
                          double windowMs, juce::Rectangle<float> area, juce::Colour colour, float gain);

} // namespace alignpro_plugin
