#include "GlobalCorrelationPanel.h"

namespace alignpro_plugin {

using namespace theme;

namespace {
void drawMiniBars(juce::Graphics& g, juce::Rectangle<float> r, float value, juce::Colour colour)
{
    const int bars = 7;
    const float gap = 3.0f;
    const float w = (r.getWidth() - gap * (float) (bars - 1)) / (float) bars;
    const float heights[bars] = { 0.35f, 0.6f, 0.45f, 0.85f, 0.55f, 0.95f, 0.7f };
    for (int i = 0; i < bars; ++i)
    {
        const float h = r.getHeight() * heights[i] * juce::jmax(0.25f, value);
        const float x = r.getX() + (float) i * (w + gap);
        g.setColour(colour.withAlpha(0.35f + 0.65f * heights[i]));
        g.fillRoundedRectangle(x, r.getBottom() - h, w, h, 1.5f);
    }
}
} // namespace

void GlobalCorrelationPanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced(16, 8);
    g.setColour(textDim);
    g.setFont(labelFont());
    g.drawText("GLOBAL CORRELATION", r.removeFromTop(16), juce::Justification::centredLeft);

    const bool has = state_.hasAnalysis();
    const float before = state_.analysis.globalCorrelationBefore;
    const float after  = state_.analysis.globalCorrelationAfter;

    auto row = r.withTrimmedTop(2);
    const int half = row.getWidth() / 2 - 16;
    auto left  = row.removeFromLeft(half);
    auto arrow = row.removeFromLeft(32);
    auto right = row;

    auto drawSide = [&](juce::Rectangle<int> area, const juce::String& label, float value, juce::Colour colour)
    {
        auto textArea = area.removeFromLeft(area.getWidth() / 2 + 6);
        g.setColour(textDim);
        g.setFont(font(10.0f, true).withExtraKerningFactor(0.1f));
        g.drawText(label, textArea.removeFromTop(14), juce::Justification::centredLeft);
        g.setColour(has ? textPrimary : textFaint);
        g.setFont(font(30.0f, true));
        g.drawText(has ? juce::String(value, 2) : "--", textArea, juce::Justification::centredLeft);
        drawMiniBars(g, area.reduced(4, 6).toFloat(), has ? juce::jmax(0.0f, value) : 0.3f, has ? colour : textFaint);
    };
    drawSide(left, "BEFORE", before, has ? correlationColour(before) : textFaint);
    drawSide(right, "AFTER", after, has ? correlationColour(after) : textFaint);

    g.setColour(textDim);
    juce::Path p;
    auto c = arrow.toFloat().getCentre().translated(0.0f, 4.0f);
    p.startNewSubPath(c.x - 8.0f, c.y);
    p.lineTo(c.x + 8.0f, c.y);
    p.startNewSubPath(c.x + 3.0f, c.y - 5.0f);
    p.lineTo(c.x + 8.0f, c.y);
    p.lineTo(c.x + 3.0f, c.y + 5.0f);
    g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace alignpro_plugin
