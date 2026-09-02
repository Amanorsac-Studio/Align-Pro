// CORRELATION MATRIX panel (centre column "MATRIX" tab): N x N heatmap of every analysed track.
// Toggle between Relation (SessionAnalysis::relationMatrix, 0..1), Before and After (signed
// zero-lag correlation, -1..1). Values printed in the cells, group membership shown as coloured
// bars on both axes. Clicking a cell selects that pair and shows both numbers in a caption.
#pragma once
#include "Theme.h"
#include <functional>

namespace alignpro_plugin {

class MatrixView final : public PanelComponent {
public:
    enum class Mode { Relation, Before, After };
    explicit MatrixView(const UiState& state);
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void setMode(Mode m);
    Mode mode() const { return mode_; }
    juce::String getTooltip() override;
    /// Called with the two track ids of a clicked cell (first = row).
    std::function<void(int trackA, int trackB)> onPairSelected;
private:
    void paintContent(juce::Graphics&, juce::Rectangle<int>) override;
    const std::vector<float>& matrix() const;
    juce::Colour cellColour(float v) const;
    juce::Rectangle<int> gridArea() const;   ///< cells only (local coords)
    bool cellAt(juce::Point<int> p, int& i, int& j) const;

    const UiState& state_;
    juce::TextButton relation_ { "Relation" }, before_ { "Before" }, after_ { "After" };
    Mode mode_ = Mode::Relation;
    int selI_ = -1, selJ_ = -1;
    int hoverI_ = -1, hoverJ_ = -1;
};

} // namespace alignpro_plugin
