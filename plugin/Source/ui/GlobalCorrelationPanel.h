// "GLOBAL CORRELATION" panel: BEFORE value + amber bars, arrow, AFTER value + green bars.
#pragma once
#include "Theme.h"

namespace alignpro_plugin {

class GlobalCorrelationPanel final : public juce::Component {
public:
    explicit GlobalCorrelationPanel(const UiState& state) : state_(state) {}
    void paint(juce::Graphics&) override;
private:
    const UiState& state_;
};

} // namespace alignpro_plugin
