// "GLOBAL CORRELATION" panel: BEFORE value + amber bars, arrow, AFTER value + green bars.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class GlobalCorrelationPanel final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit GlobalCorrelationPanel(const UiState& state) : state_(state)
    {
        setTooltip("Average correlation of every aligned mic with its group reference, before and after "
                   "alignment (+1 = identical, 0 = unrelated, -1 = polarity inverted).");
    }
    void paint(juce::Graphics&) override;
private:
    const UiState& state_;
};

} // namespace alignpro_plugin
