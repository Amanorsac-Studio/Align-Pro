// PHASE CORRECTION panel (centre column): log-frequency axis 20 Hz - 20 kHz, +/-180 degrees,
// grey "before" band-phase curve and cyan "after" curve for the selected track.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class PhaseCorrectionView final : public PanelComponent {
public:
    explicit PhaseCorrectionView(const UiState& state)
        : PanelComponent("Phase Correction",
                         "PHASE CORRECTION\nPhase difference between the selected mic and its reference, per frequency "
                         "band (20 Hz - 20 kHz). Grey = before, cyan = after time alignment + all-pass correction. "
                         "The closer the cyan curve hugs 0 degrees, the more coherently the two mics sum."),
          state_(state) {}
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void paintTitleExtras(juce::Graphics&, juce::Rectangle<int>) override;
    const UiState& state_;
};

} // namespace alignpro_plugin
