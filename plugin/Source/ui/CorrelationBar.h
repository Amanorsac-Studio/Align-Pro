// CORRELATION panel: red -> amber -> green gradient bar, scale -1 / 0 / +1, BEFORE and AFTER
// rows with markers for the selected track (or the session average when none is selected).
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class CorrelationBar final : public PanelComponent {
public:
    explicit CorrelationBar(const UiState& state)
        : PanelComponent("Correlation",
                         "CORRELATION\nZero-lag correlation between the selected mic and its group reference, before and "
                         "after alignment: +1 = identical (adds up perfectly), 0 = unrelated, -1 = polarity inverted "
                         "(cancels). With no track selected the session average is shown."),
          state_(state) {}
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    const UiState& state_;
};

} // namespace alignpro_plugin
