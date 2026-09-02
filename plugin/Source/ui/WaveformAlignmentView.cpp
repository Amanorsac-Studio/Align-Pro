#include "WaveformAlignmentView.h"

namespace alignpro_plugin {

using namespace theme;

void drawBeforeAfterLegend(juce::Graphics& g, juce::Rectangle<int> row)
{
    g.setFont(font(10.5f, true).withExtraKerningFactor(0.1f));
    auto drawEntry = [&](const juce::String& label, juce::Colour colour)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), label) + 4;
        auto textArea = row.removeFromRight(w);
        g.setColour(textDim);
        g.drawText(label, textArea, juce::Justification::centredRight);
        auto line = row.removeFromRight(18).withSizeKeepingCentre(14, 2).toFloat();
        g.setColour(colour);
        g.fillRoundedRectangle(line, 1.0f);
        row.removeFromRight(16);
    };
    drawEntry("AFTER", accent);
    drawEntry("BEFORE", waveBefore);
}

void drawWaveform(juce::Graphics& g, const std::vector<float>& samples, juce::Rectangle<float> area,
                  juce::Colour colour, float thickness, float gain)
{
    if (samples.size() < 2)
        return;
    juce::Path p;
    const float cy = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    const size_t n = samples.size();
    for (size_t i = 0; i < n; ++i)
    {
        const float x = area.getX() + area.getWidth() * (float) i / (float) (n - 1);
        const float y = cy - juce::jlimit(-1.0f, 1.0f, samples[i] * gain) * half;
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
    }
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void WaveformAlignmentView::paintTitleExtras(juce::Graphics& g, juce::Rectangle<int> row)
{
    drawBeforeAfterLegend(g, row);
}

void WaveformAlignmentView::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    area = area.reduced(16, 0).withTrimmedBottom(10);
    const auto* grp = state_.group(state_.selectedGroupIdx);
    if (grp == nullptr || grp->trackIds.empty())
    {
        drawPlaceholder(g, area, state_.hasAnalysis() ? "Select a group to view its lanes" : "Press ALIGN ALL to analyse");
        return;
    }

    auto axisRow = area.removeFromBottom(22);
    const int labelW = 150;
    auto lanesArea = area;
    auto plotArea = lanesArea.withTrimmedLeft(labelW).toFloat();

    // background grid: vertical lines at -2..+2 ms
    for (int i = 0; i <= 4; ++i)
    {
        const float x = plotArea.getX() + plotArea.getWidth() * (float) i / 4.0f;
        g.setColour(i == 2 ? textDim.withAlpha(0.6f) : grid);
        g.drawLine(x, plotArea.getY(), x, plotArea.getBottom(), i == 2 ? 1.2f : 1.0f);
        g.setColour(textDim);
        g.setFont(font(11.0f));
        static const char* labels[] = { "-2 ms", "-1 ms", "0", "+1 ms", "+2 ms" };
        g.drawText(labels[i], juce::Rectangle<int>((int) x - 30, axisRow.getY() + 4, 60, 16), juce::Justification::centred);
    }

    const int lanes = (int) grp->trackIds.size();
    const float laneH = plotArea.getHeight() / (float) lanes;
    // 6 ms excerpt covers the -3..+3 ms window; the axis shows -2..+2 ms => crop 1/6 on each side
    const double excerptMs = 6.0;
    const double visibleMs = 4.0;
    const float cropFrac = (float) ((excerptMs - visibleMs) / (2.0 * excerptMs));

    for (int li = 0; li < lanes; ++li)
    {
        const int id = grp->trackIds[(size_t) li];
        const auto* t = state_.track(id);
        auto lane = juce::Rectangle<float>(plotArea.getX(), plotArea.getY() + laneH * (float) li, plotArea.getWidth(), laneH);
        if (li > 0)
        {
            g.setColour(grid);
            g.drawLine(lanesArea.toFloat().getX(), lane.getY(), lane.getRight(), lane.getY(), 1.0f);
        }
        const bool selected = state_.selectedTrackId == id;
        if (selected)
        {
            g.setColour(accent.withAlpha(0.05f));
            g.fillRect(juce::Rectangle<float>((float) lanesArea.getX(), lane.getY(), (float) lanesArea.getWidth(), laneH));
        }

        // lane label
        auto label = juce::Rectangle<int>(lanesArea.getX(), (int) lane.getY(), labelW - 10, (int) laneH);
        g.setFont(font(13.0f, true));
        juce::String name = state_.trackName(id);
        if (t != nullptr && t->isReference)
        {
            g.setColour(textPrimary);
            g.drawText(name + " (REF)", label, juce::Justification::centredLeft, true);
        }
        else
        {
            const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), name + " ");
            g.setColour(textPrimary);
            g.drawText(name, label.removeFromLeft(juce::jmin(w, label.getWidth() - 60)), juce::Justification::centredLeft, true);
            g.setColour(accent);
            g.drawText(t != nullptr ? formatDelayMs(t->alignment.delayMs) : juce::String("--"), label, juce::Justification::centredLeft);
        }

        if (t == nullptr || t->waveformBefore.empty())
        {
            g.setColour(textFaint);
            g.setFont(font(11.0f));
            g.drawText("no excerpt", lane.toNearestInt(), juce::Justification::centred);
            continue;
        }
        // crop the excerpt to the visible window
        auto crop = [cropFrac](const std::vector<float>& v)
        {
            const size_t n = v.size();
            const size_t a = (size_t) ((float) n * cropFrac);
            const size_t b = n - a;
            return std::vector<float>(v.begin() + (long) a, v.begin() + (long) b);
        };
        auto wave = lane.reduced(0.0f, laneH * 0.12f);
        drawWaveform(g, crop(t->waveformBefore), wave, waveBefore.withAlpha(0.85f), 1.4f, 0.95f);
        if (! t->waveformAfter.empty())
            drawWaveform(g, crop(t->waveformAfter), wave, accent, 1.8f, 0.95f);
    }
}

} // namespace alignpro_plugin
