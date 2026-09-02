#include "PhaseCorrectionView.h"
#include "WaveformAlignmentView.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr float kMinHz = 20.0f;
constexpr float kMaxHz = 20000.0f;

float hzToX(float hz, juce::Rectangle<float> area)
{
    const float t = std::log(juce::jlimit(kMinHz, kMaxHz, hz) / kMinHz) / std::log(kMaxHz / kMinHz);
    return area.getX() + t * area.getWidth();
}

float degToY(float deg, juce::Rectangle<float> area)
{
    return area.getCentreY() - juce::jlimit(-180.0f, 180.0f, deg) / 180.0f * area.getHeight() * 0.5f;
}

void drawPhaseCurve(juce::Graphics& g, const std::vector<alignpro::BandPhase>& bands, juce::Rectangle<float> plot,
                    juce::Colour colour, float thickness)
{
    if (bands.size() < 2)
        return;
    juce::Path p;
    bool first = true;
    for (auto& b : bands)
    {
        const float x = hzToX(b.centreHz, plot);
        const float y = degToY(juce::radiansToDegrees(b.phaseDiffRad), plot);
        if (first) { p.startNewSubPath(x, y); first = false; }
        else p.lineTo(x, y);
    }
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace

void PhaseCorrectionView::paintTitleExtras(juce::Graphics& g, juce::Rectangle<int> row)
{
    drawBeforeAfterLegend(g, row);
}

void PhaseCorrectionView::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    area = area.reduced(16, 0).withTrimmedBottom(8);
    auto axisRow = area.removeFromBottom(20);
    auto yLabels = area.removeFromLeft(44);
    auto plot = area.toFloat().reduced(0.0f, 8.0f);

    // grid
    g.setFont(font(11.0f));
    for (int i = 0; i < 3; ++i)
    {
        const float deg = 180.0f - 180.0f * (float) i;
        const float y = degToY(deg, plot);
        g.setColour(i == 1 ? textDim.withAlpha(0.5f) : grid);
        g.drawLine(plot.getX(), y, plot.getRight(), y, 1.0f);
        g.setColour(textDim);
        const juce::String label = i == 0 ? "+180" : (i == 1 ? "0" : "-180");
        g.drawText(label, juce::Rectangle<int>(yLabels.getX(), (int) y - 8, yLabels.getWidth() - 8, 16), juce::Justification::centredRight);
    }
    for (float deg : { 90.0f, -90.0f })
    {
        const float y = degToY(deg, plot);
        g.setColour(grid.withAlpha(0.6f));
        g.drawLine(plot.getX(), y, plot.getRight(), y, 1.0f);
    }
    struct Tick { float hz; const char* label; };
    static const Tick ticks[] = { { 20.0f, "20" }, { 50.0f, nullptr }, { 100.0f, "100" }, { 200.0f, nullptr }, { 500.0f, nullptr },
                                  { 1000.0f, "1k" }, { 2000.0f, nullptr }, { 5000.0f, nullptr }, { 10000.0f, "10k" }, { 20000.0f, "20k" } };
    for (auto& t : ticks)
    {
        const float x = hzToX(t.hz, plot);
        g.setColour(t.label != nullptr ? grid.brighter(0.3f) : grid);
        g.drawLine(x, plot.getY(), x, plot.getBottom(), 1.0f);
        if (t.label != nullptr)
        {
            g.setColour(textDim);
            g.drawText(t.label, juce::Rectangle<int>((int) x - 20, axisRow.getY() + 3, 40, 16), juce::Justification::centred);
        }
    }
    g.setColour(textFaint);
    g.setFont(font(10.0f));
    g.drawText("Hz", axisRow.removeFromRight(24).withTrimmedTop(3), juce::Justification::centredRight);

    const auto* t = state_.selectedTrack();
    if (t == nullptr || t->correction.bandPhaseBefore.empty())
    {
        drawPlaceholder(g, plot.toNearestInt(), state_.hasAnalysis() ? (t != nullptr && t->isReference ? "Reference track - no correction" : "Select a track")
                                                                     : "Press ALIGN ALL to analyse");
        return;
    }
    drawPhaseCurve(g, t->correction.bandPhaseBefore, plot, waveBefore.withAlpha(0.85f), 1.6f);
    drawPhaseCurve(g, t->correction.bandPhaseAfter, plot, accent, 2.0f);
}

} // namespace alignpro_plugin
