#include "MatrixView.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr int kRowLabelW = 118;   ///< left column with the track names
constexpr int kColLabelH = 96;    ///< top row with the rotated track names
constexpr int kCaptionH  = 30;
constexpr int kBarW      = 5;     ///< group colour bar on each axis

const char* const kInfo =
    "CORRELATION MATRIX\nHow every track relates to every other one.\n"
    "Relation: peak correlation at the best delay (0..1) - how much two mics share, whatever the timing. "
    "High values across groups mean bleed.\n"
    "Before / After: signed zero-lag correlation (-1..1) of the raw / aligned tracks - what summing them does. "
    "Green = adds up, red = cancels, dark = unrelated.\n"
    "Coloured bars on the axes show the group of each track. Click a cell to compare a pair.";
}

MatrixView::MatrixView(const UiState& state) : PanelComponent("Correlation Matrix", kInfo), state_(state)
{
    for (auto* b : { &relation_, &before_, &after_ })
    {
        addAndMakeVisible(b);
        b->getProperties().set("style", "segment");
        b->setClickingTogglesState(true);
        b->setRadioGroupId(5005);
    }
    relation_.setToggleState(true, juce::dontSendNotification);
    relation_.onClick = [this] { setMode(Mode::Relation); };
    before_.onClick = [this] { setMode(Mode::Before); };
    after_.onClick = [this] { setMode(Mode::After); };
    relation_.setTooltip("Relation: peak correlation at the best delay (0..1) - how related two mics are regardless of timing");
    before_.setTooltip("Before: zero-lag correlation of the raw tracks (-1..1) - what summing them did before alignment");
    after_.setTooltip("After: zero-lag correlation of the aligned + corrected tracks (-1..1)");
}

void MatrixView::setMode(Mode m)
{
    mode_ = m;
    relation_.setToggleState(m == Mode::Relation, juce::dontSendNotification);
    before_.setToggleState(m == Mode::Before, juce::dontSendNotification);
    after_.setToggleState(m == Mode::After, juce::dontSendNotification);
    repaint();
}

void MatrixView::resized()
{
    auto row = getLocalBounds().removeFromTop(38).reduced(16, 0).withSizeKeepingCentre(getWidth() - 32, 24);
    auto seg = row.removeFromRight(250);
    const int w = seg.getWidth() / 3;
    relation_.setBounds(seg.removeFromLeft(w).reduced(1));
    before_.setBounds(seg.removeFromLeft(w).reduced(1));
    after_.setBounds(seg.reduced(1));
}

const std::vector<float>& MatrixView::matrix() const
{
    switch (mode_)
    {
        case Mode::Before: return state_.analysis.correlationBefore;
        case Mode::After:  return state_.analysis.correlationAfter;
        case Mode::Relation: break;
    }
    return state_.analysis.relationMatrix;
}

juce::Colour MatrixView::cellColour(float v) const
{
    const auto dark = background.brighter(0.06f);
    if (mode_ == Mode::Relation)
        return dark.interpolatedWith(accent, juce::jlimit(0.0f, 1.0f, v));
    v = juce::jlimit(-1.0f, 1.0f, v);
    return v >= 0.0f ? dark.interpolatedWith(green, v) : dark.interpolatedWith(red, -v);
}

juce::Rectangle<int> MatrixView::gridArea() const
{
    auto area = contentArea().reduced(16, 0).withTrimmedBottom(10);
    area.removeFromBottom(kCaptionH);
    area.removeFromTop(kColLabelH);
    area.removeFromLeft(kRowLabelW);
    // square-ish cells: shrink the larger dimension
    const int N = juce::jmax(1, (int) state_.analysis.tracks.size());
    const int cell = juce::jmin(area.getWidth() / N, area.getHeight() / N);
    return area.withSize(cell * N, cell * N);
}

bool MatrixView::cellAt(juce::Point<int> p, int& i, int& j) const
{
    const int N = (int) state_.analysis.tracks.size();
    auto cells = gridArea();
    if (N == 0 || ! cells.contains(p))
        return false;
    const int cell = cells.getWidth() / N;
    i = (p.getY() - cells.getY()) / cell;
    j = (p.getX() - cells.getX()) / cell;
    return i >= 0 && i < N && j >= 0 && j < N;
}

void MatrixView::mouseDown(const juce::MouseEvent& e)
{
    int i, j;
    if (cellAt(e.getPosition(), i, j))
    {
        selI_ = i;
        selJ_ = j;
        if (onPairSelected)
            onPairSelected(state_.analysis.tracks[(size_t) i].trackId, state_.analysis.tracks[(size_t) j].trackId);
        repaint();
    }
}

void MatrixView::mouseMove(const juce::MouseEvent& e)
{
    int i = -1, j = -1;
    cellAt(e.getPosition(), i, j);
    if (i != hoverI_ || j != hoverJ_)
    {
        hoverI_ = i;
        hoverJ_ = j;
        repaint();
    }
}

void MatrixView::mouseExit(const juce::MouseEvent&)
{
    hoverI_ = hoverJ_ = -1;
    repaint();
}

juce::String MatrixView::getTooltip()
{
    if (auto s = PanelComponent::getTooltip(); s.isNotEmpty())
        return s;
    int i, j;
    if (! cellAt(getMouseXYRelative(), i, j))
        return {};
    const auto& a = state_.analysis;
    const size_t N = a.tracks.size();
    auto at = [&](const std::vector<float>& m) { return m.size() == N * N ? juce::String(m[(size_t) i * N + (size_t) j], 2) : juce::String("--"); };
    return state_.trackName(a.tracks[(size_t) i].trackId) + " vs " + state_.trackName(a.tracks[(size_t) j].trackId)
         + ": relation " + at(a.relationMatrix) + ", before " + at(a.correlationBefore) + ", after " + at(a.correlationAfter);
}

void MatrixView::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    area = area.reduced(16, 0).withTrimmedBottom(10);
    const auto& a = state_.analysis;
    const size_t N = a.tracks.size();
    const auto& m = matrix();
    if (N == 0 || m.size() != N * N)
    {
        drawPlaceholder(g, area, N == 0 ? kNotAnalysedHint : "Matrix not available for this analysis - press ALIGN ALL again");
        return;
    }
    auto caption = area.removeFromBottom(kCaptionH);
    auto cells = gridArea();
    const int cell = cells.getWidth() / (int) N;
    const int Ni = (int) N;

    // axis labels + group bars
    for (int k = 0; k < Ni; ++k)
    {
        const auto& t = a.tracks[(size_t) k];
        const auto colour = t.groupIndex >= 0 ? groupColour(t.groupIndex) : textFaint;
        const juce::String name = state_.trackName(t.trackId);
        const bool hl = k == selI_ || k == selJ_ || k == hoverI_ || k == hoverJ_;
        // row label (left)
        auto row = juce::Rectangle<int>(cells.getX() - kRowLabelW, cells.getY() + k * cell, kRowLabelW, cell);
        g.setColour(colour);
        g.fillRoundedRectangle(row.removeFromRight(kBarW + 3).withSizeKeepingCentre(kBarW, cell - 4).toFloat(), 2.0f);
        g.setColour(hl ? textPrimary : textDim);
        g.setFont(font(juce::jlimit(9.0f, 13.0f, (float) cell * 0.3f), hl));
        g.drawText(name, row.withTrimmedRight(6), juce::Justification::centredRight, true);
        // column label (top, rotated 90 degrees)
        auto col = juce::Rectangle<int>(cells.getX() + k * cell, cells.getY() - kColLabelH, cell, kColLabelH);
        g.setColour(colour);
        g.fillRoundedRectangle(col.removeFromBottom(kBarW + 3).withSizeKeepingCentre(cell - 4, kBarW).toFloat(), 2.0f);
        {
            juce::Graphics::ScopedSaveState ss(g);
            const auto c = col.toFloat();
            g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, c.getCentreX(), c.getCentreY()));
            auto rotated = juce::Rectangle<float>(c.getHeight(), c.getWidth()).withCentre(c.getCentre()).toNearestInt();
            g.setColour(hl ? textPrimary : textDim);
            g.drawText(name, rotated.withTrimmedLeft(6), juce::Justification::centredLeft, true);
        }
    }

    // cells
    for (int i = 0; i < Ni; ++i)
        for (int j = 0; j < Ni; ++j)
        {
            const float v = m[(size_t) i * N + (size_t) j];
            auto r = juce::Rectangle<int>(cells.getX() + j * cell, cells.getY() + i * cell, cell, cell).reduced(1);
            g.setColour(i == j ? background.brighter(0.03f) : cellColour(v));
            g.fillRoundedRectangle(r.toFloat(), 3.0f);
            const bool selected = i == selI_ && j == selJ_;
            const bool hovered = i == hoverI_ && j == hoverJ_;
            if (selected || hovered)
            {
                g.setColour(selected ? textPrimary : textPrimary.withAlpha(0.5f));
                g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 3.0f, selected ? 2.0f : 1.0f);
            }
            if (cell >= 22)
            {
                const bool bright = std::abs(v) > 0.55f;
                g.setColour(i == j ? textFaint : (bright ? background : textPrimary.withAlpha(0.85f)));
                g.setFont(font(juce::jlimit(9.0f, 13.0f, (float) cell * 0.28f), bright));
                g.drawText(juce::String(v, 2), r, juce::Justification::centred);
            }
        }

    // colour scale legend (top-left corner above the row labels)
    {
        auto legend = juce::Rectangle<int>(cells.getX() - kRowLabelW, cells.getY() - kColLabelH, kRowLabelW - 12, 14);
        const int steps = 24;
        const float w = (float) legend.getWidth() / (float) steps;
        for (int s = 0; s < steps; ++s)
        {
            const float v = mode_ == Mode::Relation ? (float) s / (float) (steps - 1) : -1.0f + 2.0f * (float) s / (float) (steps - 1);
            g.setColour(cellColour(v));
            g.fillRect((float) legend.getX() + w * (float) s, (float) legend.getY(), w + 0.5f, (float) legend.getHeight());
        }
        g.setColour(textFaint);
        g.setFont(font(9.5f));
        auto lab = legend.translated(0, 16);
        g.drawText(mode_ == Mode::Relation ? "0" : "-1", lab, juce::Justification::centredLeft);
        g.drawText(mode_ == Mode::Relation ? "1" : "+1", lab, juce::Justification::centredRight);
        if (mode_ != Mode::Relation)
            g.drawText("0", lab, juce::Justification::centred);
    }

    // caption
    g.setFont(font(12.5f));
    if (selI_ >= 0 && selI_ < Ni && selJ_ >= 0 && selJ_ < Ni)
    {
        auto at = [&](const std::vector<float>& mm) { return mm.size() == N * N ? juce::String(mm[(size_t) selI_ * N + (size_t) selJ_], 2) : juce::String("--"); };
        const auto nameA = state_.trackName(a.tracks[(size_t) selI_].trackId);
        const auto nameB = state_.trackName(a.tracks[(size_t) selJ_].trackId);
        g.setColour(textPrimary);
        const auto head = nameA + " vs " + nameB + ":  ";
        const int hw = textWidth(font(12.5f, true), head);
        g.setFont(font(12.5f, true));
        g.drawText(head, caption.removeFromLeft(hw), juce::Justification::centredLeft);
        g.setFont(font(12.5f));
        g.setColour(textDim);
        g.drawText("relation " + at(a.relationMatrix) + ",  before " + at(a.correlationBefore) + ",  after " + at(a.correlationAfter),
                   caption, juce::Justification::centredLeft);
    }
    else
    {
        g.setColour(textFaint);
        g.drawText("Click a cell to compare a pair of tracks.", caption, juce::Justification::centredLeft);
    }
}

} // namespace alignpro_plugin
