#include "CorrelationBar.h"

namespace alignpro_plugin {

using namespace theme;

void CorrelationBar::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    area = area.reduced(16, 0).withTrimmedBottom(10);
    const bool has = state_.hasAnalysis();
    float before = state_.analysis.globalCorrelationBefore;
    float after  = state_.analysis.globalCorrelationAfter;
    if (const auto* t = state_.selectedTrack(); t != nullptr && ! t->isReference)
    {
        before = t->alignment.correlationBefore;
        after  = t->alignment.correlationAfter;
    }

    auto rows = area;
    const int labelW = 120;
    auto barArea = rows.withTrimmedLeft(labelW).toFloat();
    auto scaleRow = barArea.removeFromBottom(16.0f);
    auto bar = barArea.withSizeKeepingCentre(barArea.getWidth(), 14.0f).translated(0.0f, -2.0f);

    juce::ColourGradient grad(red, bar.getX(), 0.0f, green, bar.getRight(), 0.0f, false);
    grad.addColour(0.62, amber);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(bar, 7.0f);
    g.setColour(background.withAlpha(0.35f));
    g.drawRoundedRectangle(bar.reduced(0.5f), 7.0f, 1.0f);

    auto xFor = [bar](float v) { return bar.getX() + (juce::jlimit(-1.0f, 1.0f, v) + 1.0f) * 0.5f * bar.getWidth(); };

    g.setFont(font(11.0f));
    g.setColour(textDim);
    for (auto v : { -1.0f, 0.0f, 1.0f })
    {
        const float x = xFor(v);
        g.setColour(textFaint);
        g.drawLine(x, bar.getBottom() + 1.0f, x, bar.getBottom() + 5.0f, 1.0f);
        g.setColour(textDim);
        g.drawText(v < 0.0f ? "-1" : (v > 0.0f ? "+1" : "0"), juce::Rectangle<int>((int) x - 16, (int) scaleRow.getY() + 2, 32, 14), juce::Justification::centred);
    }

    // BEFORE row (above the bar) and AFTER row (below), both with textPrimary labels on the left
    auto labels = rows.removeFromLeft(labelW);
    auto rowBefore = labels.removeFromTop(labels.getHeight() / 2);
    auto rowAfter = labels;

    auto drawRow = [&](juce::Rectangle<int> r, const juce::String& name, float value, bool above)
    {
        g.setColour(textDim);
        g.setFont(font(10.0f, true).withExtraKerningFactor(0.1f));
        auto valueArea = r.reduced(0, 2);
        g.drawText(name, valueArea.removeFromLeft(56), juce::Justification::centredLeft);
        g.setColour(has ? correlationColour(value) : textFaint);
        g.setFont(font(20.0f, true));
        g.drawText(has ? juce::String(value, 2) : "--", valueArea, juce::Justification::centredLeft);
        if (! has)
            return;
        const float x = xFor(value);
        juce::Path marker;
        if (above)
            marker.addTriangle(x - 6.0f, bar.getY() - 9.0f, x + 6.0f, bar.getY() - 9.0f, x, bar.getY() - 1.0f);
        else
            marker.addTriangle(x - 6.0f, bar.getBottom() + 9.0f, x + 6.0f, bar.getBottom() + 9.0f, x, bar.getBottom() + 1.0f);
        g.setColour(correlationColour(value));
        g.fillPath(marker);
        g.setColour(textPrimary);
        g.setFont(font(10.0f, true));
        g.drawText(juce::String(value, 2),
                   juce::Rectangle<int>((int) x - 20, above ? (int) bar.getY() - 24 : (int) bar.getBottom() + 9, 40, 14),
                   juce::Justification::centred);
    };
    drawRow(rowBefore, "BEFORE", before, true);
    drawRow(rowAfter, "AFTER", after, false);
}

} // namespace alignpro_plugin
