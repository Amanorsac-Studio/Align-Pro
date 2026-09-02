// PHASE CORRECTION panel (centre column): log-frequency axis 20 Hz - 20 kHz, +/-180 degrees,
// grey "before" band-phase curve and cyan "after" curve for the selected track.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class PhaseCorrectionView final : public PanelComponent {
public:
    explicit PhaseCorrectionView(const UiState& state) : PanelComponent("Phase Correction"), state_(state) {}
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    void paintTitleExtras(juce::Graphics&, juce::Rectangle<int>) override;
    const UiState& state_;
};

} // namespace alignpro_plugin
