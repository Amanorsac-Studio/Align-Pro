#include "WaveformAlignmentView.h"
#include <algorithm>
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

namespace {
const char* const kInfo =
    "WAVEFORMS\nThe loudest hit of the selected group, one lane per mic. Grey is the recording, blue is the "
    "aligned mic. When the mics are aligned, the blue hits start together at the line marked 0.";
}

void drawBeforeAfterLegend(juce::Graphics& g, juce::Rectangle<int> row)
{
    g.setFont(font(10.5f, true).withExtraKerningFactor(0.1f));
    auto drawEntry = [&](const juce::String& label, juce::Colour colour)
    {
        const int w = textWidth(g.getCurrentFont(), label) + 4;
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

void drawWaveformEnvelope(juce::Graphics& g, const std::vector<float>& samples, int centreIndex, double sampleRate,
                          double windowMs, juce::Rectangle<float> area, juce::Colour colour, float gain)
{
    const int n = (int) samples.size();
    if (n < 2 || area.getWidth() < 2.0f || sampleRate <= 0.0)
        return;
    const float cy = area.getCentreY();
    const float half = area.getHeight() * 0.5f;
    const int W = (int) area.getWidth();
    const double samplesPerPixel = 2.0 * windowMs * 0.001 * sampleRate / (double) W;
    auto sampleAtPixel = [&](int px) { return (double) centreIndex + (-windowMs + 2.0 * windowMs * (double) px / (double) W) * 0.001 * sampleRate; };
    auto yOf = [&](float v) { return cy - juce::jlimit(-1.0f, 1.0f, v * gain) * half; };

    g.setColour(colour);
    if (samplesPerPixel >= 1.0)
    {
        for (int px = 0; px < W; ++px)
        {
            const double s0 = sampleAtPixel(px), s1 = sampleAtPixel(px + 1);
            int i0 = (int) std::floor(s0), i1 = (int) std::floor(s1);
            if (i1 <= i0) i1 = i0 + 1;
            i0 = juce::jmax(0, i0);
            i1 = juce::jmin(n, i1 + 1);   // include the next column's first sample: columns always touch
            if (i0 >= i1)
                continue;
            float lo = samples[(size_t) i0], hi = lo;
            for (int i = i0 + 1; i < i1; ++i)
            {
                lo = juce::jmin(lo, samples[(size_t) i]);
                hi = juce::jmax(hi, samples[(size_t) i]);
            }
            const float yTop = yOf(hi), yBot = yOf(lo);
            g.fillRect(area.getX() + (float) px, yTop, 1.0f, juce::jmax(1.0f, yBot - yTop));
        }
        return;
    }

    // fewer samples than pixels: interpolated curve, filled to the centre line + stroked
    juce::Path line, fill;
    bool first = true;
    float firstX = 0.0f, lastX = 0.0f;
    for (int px = 0; px <= W; ++px)
    {
        const double s = sampleAtPixel(px);
        const int i = (int) std::floor(s);
        if (i < 0 || i + 1 >= n)
            continue;
        const float frac = (float) (s - (double) i);
        const float v = samples[(size_t) i] + (samples[(size_t) i + 1] - samples[(size_t) i]) * frac;
        const float x = area.getX() + (float) px;
        const float y = yOf(v);
        if (first) { line.startNewSubPath(x, y); fill.startNewSubPath(x, cy); fill.lineTo(x, y); firstX = x; first = false; }
        else { line.lineTo(x, y); fill.lineTo(x, y); }
        lastX = x;
    }
    if (first)
        return;
    fill.lineTo(lastX, cy);
    fill.lineTo(firstX, cy);
    fill.closeSubPath();
    g.setColour(colour.withMultipliedAlpha(0.45f));
    g.fillPath(fill);
    g.setColour(colour);
    g.strokePath(line, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

WaveformAlignmentView::WaveformAlignmentView(const UiState& state)
    : PanelComponent("Waveforms", kInfo), state_(state)
{
    for (auto* b : { &zoom1_, &zoom4_ })
    {
        addAndMakeVisible(b);
        b->getProperties().set("style", "segment");
        b->setClickingTogglesState(true);
        b->setRadioGroupId(4004);
    }
    zoom1_.setToggleState(true, juce::dontSendNotification);
    zoom1_.onClick = [this] { setZoomed(false); };
    zoom4_.onClick = [this] { setZoomed(true); };
    zoom1_.setTooltip("Zoom x1: +/-20 ms around the transient");
    zoom4_.setTooltip("Zoom x4: +/-5 ms around the transient - shows sub-millisecond offsets");
}

void WaveformAlignmentView::setZoomed(bool z)
{
    zoomed_ = z;
    zoom1_.setToggleState(! z, juce::dontSendNotification);
    zoom4_.setToggleState(z, juce::dontSendNotification);
    repaint();
}

void WaveformAlignmentView::resized()
{
    auto row = getLocalBounds().removeFromTop(38).reduced(16, 0).withSizeKeepingCentre(getWidth() - 32, 24);
    row.removeFromRight(170);   // legend
    auto z = row.removeFromRight(96);
    zoom1_.setBounds(z.removeFromLeft(48).reduced(1));
    zoom4_.setBounds(z.reduced(1));
}

void WaveformAlignmentView::refresh()
{
    zoom1_.setVisible(state_.hasAnalysis());
    zoom4_.setVisible(state_.hasAnalysis());
    repaint();
}

void WaveformAlignmentView::paintTitleExtras(juce::Graphics& g, juce::Rectangle<int> row)
{
    if (! state_.hasAnalysis())
        return;
    drawBeforeAfterLegend(g, row);
    g.setColour(textFaint);
    g.setFont(font(10.0f, true).withExtraKerningFactor(0.1f));
    g.drawText("ZOOM", row.withRight(zoom1_.getX() - 6).removeFromRight(40), juce::Justification::centredRight);
    auto z = juce::Rectangle<int>(zoom1_.getX() - 2, zoom1_.getY() - 2, zoom4_.getRight() - zoom1_.getX() + 4, zoom1_.getHeight() + 4).toFloat();
    g.setColour(border);
    g.drawRoundedRectangle(z, 7.0f, 1.0f);
}

void WaveformAlignmentView::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    area = area.reduced(16, 0).withTrimmedBottom(10);
    const auto* grp = state_.group(state_.selectedGroupIdx);
    if (! state_.hasAnalysis())
    {
        paintSteps(g, area);
        return;
    }
    if (grp == nullptr || grp->trackIds.empty())
    {
        drawPlaceholder(g, area, state_.selectedTrackId >= 0 && grp == nullptr
                                     ? state_.trackName(state_.selectedTrackId) + " is not in a group, so there is nothing to line it up with"
                                     : juce::String("Select a group on the left"));
        return;
    }
    if (std::none_of(grp->trackIds.begin(), grp->trackIds.end(), [this](int id)
                     { const auto* t = state_.track(id); return t != nullptr && ! t->waveformBefore.empty(); }))
    {
        drawPlaceholder(g, area, "The alignment was restored with your project. Press ALIGN ALL to draw the waveforms again.");
        return;
    }

    const double sr = state_.analysis.sampleRate > 0.0 ? state_.analysis.sampleRate : 48000.0;
    const int lanes = (int) grp->trackIds.size();
    // excerpt window: the excerpt is 40 ms long and centred; x1 shows all of it
    double excerptMs = 40.0;
    for (int id : grp->trackIds)
        if (const auto* t = state_.track(id); t != nullptr && ! t->waveformBefore.empty())
        {
            excerptMs = (double) t->waveformBefore.size() * 1000.0 / sr;
            break;
        }
    const double windowMs = zoomed_ ? excerptMs / 8.0 : excerptMs / 2.0;

    auto axisRow = area.removeFromBottom(22);
    const int labelW = 130;
    auto lanesArea = area;
    auto plotArea = lanesArea.withTrimmedLeft(labelW).withTrimmedRight(20).toFloat();

    // background grid + time axis
    g.setFont(font(11.0f));
    for (int i = 0; i <= 4; ++i)
    {
        const float x = plotArea.getX() + plotArea.getWidth() * (float) i / 4.0f;
        g.setColour(i == 2 ? textDim.withAlpha(0.35f) : grid);
        g.drawLine(x, plotArea.getY(), x, plotArea.getBottom(), 1.0f);
        const double ms = -windowMs + windowMs * 0.5 * (double) i;
        juce::String label;
        if (i == 2) label = "0";
        else
        {
            const bool whole = std::abs(ms - std::round(ms)) < 1e-6;
            label = (ms > 0 ? "+" : "") + (whole ? juce::String((int) std::lround(ms)) : juce::String(ms, 1)) + " ms";
        }
        g.setColour(textDim);
        g.drawText(label, juce::Rectangle<int>((int) x - 30, axisRow.getY() + 4, 60, 16), juce::Justification::centred);
    }

    const float laneH = plotArea.getHeight() / (float) lanes;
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
        label = label.withSizeKeepingCentre(label.getWidth(), juce::jmin(38, label.getHeight()));
        const bool twoLines = laneH >= 34.0f;
        g.setFont(font(13.5f, true));
        g.setColour(textPrimary);
        g.drawText(state_.trackName(id), twoLines ? label.removeFromTop(20) : label, juce::Justification::centredLeft, true);
        if (twoLines)
        {
            const bool isRef = t != nullptr && t->isReference;
            g.setFont(font(12.0f, ! isRef));
            g.setColour(isRef ? textDim : accent);
            g.drawText(isRef ? juce::String("reference") : t != nullptr ? formatDelayMs(t->alignment.delayMs) : juce::String("--"),
                       label, juce::Justification::centredLeft);
        }

        if (t == nullptr || t->waveformBefore.empty())
        {
            g.setColour(textFaint);
            g.setFont(font(11.0f));
            g.drawText(state_.isSilent(id) ? "no audio" : "press ALIGN ALL to draw", lane.toNearestInt(), juce::Justification::centred);
            continue;
        }
        // per-lane normalisation to the louder of before / after
        float peak = 1.0e-6f;
        for (float v : t->waveformBefore) peak = juce::jmax(peak, std::abs(v));
        for (float v : t->waveformAfter)  peak = juce::jmax(peak, std::abs(v));
        const float gain = 0.92f / peak;
        const int centre = state_.analysis.waveformCentreIndex > 0 ? state_.analysis.waveformCentreIndex
                                                                   : (int) t->waveformBefore.size() / 2;
        auto wave = lane.reduced(0.0f, laneH * 0.08f);
        // centre line
        g.setColour(grid.brighter(0.15f));
        g.drawLine(wave.getX(), wave.getCentreY(), wave.getRight(), wave.getCentreY(), 1.0f);
        // what is playing now is drawn strong and on top
        const auto draw = [&](const std::vector<float>& v, juce::Colour c)
        {
            if (! v.empty())
                drawWaveformEnvelope(g, v, centre, sr, windowMs, wave, c, gain);
        };
        if (state_.listenBefore)
        {
            draw(t->waveformAfter, accent.withAlpha(0.3f));
            draw(t->waveformBefore, waveBefore.brighter(0.5f));
        }
        else
        {
            if (! t->isReference)
                draw(t->waveformBefore, waveBefore.withAlpha(0.6f));
            draw(t->waveformAfter, accent.withAlpha(0.95f));
        }
    }

    // time-0 hairline on top of everything
    const float x0 = plotArea.getCentreX();
    g.setColour(textPrimary.withAlpha(0.55f));
    g.drawLine(x0, plotArea.getY(), x0, plotArea.getBottom(), 1.2f);
}

void WaveformAlignmentView::paintSteps(juce::Graphics& g, juce::Rectangle<int> area)
{
    struct Step { juce::String title, text; bool done; };
    const int n = (int) state_.instances.size();
    std::vector<Step> steps;
    steps.push_back({ "Insert AlignPro on every mic", n < 2 ? juce::String("Put it on all mics that recorded the same source, for example the whole drum kit.")
                                                            : juce::String(n) + " tracks found.", n >= 2 });
    if (! state_.araActive)
        steps.push_back({ "Play about 10 seconds", state_.readyCount >= 2 && state_.listenSeconds >= 9.0f
                              ? juce::String("Heard enough. You can stop.")
                              : juce::String("Pick a busy part where every mic is active."),
                          state_.readyCount >= 2 && state_.listenSeconds >= 9.0f });
    steps.push_back({ "Press ALIGN ALL", state_.araActive ? "No need to play first: the audio is read straight from your clips."
                                                          : "One press in any window aligns every track.", false });

    const int rowH = 84;
    auto r = area.withSizeKeepingCentre(juce::jmin(560, area.getWidth()), rowH * (int) steps.size());
    bool currentFound = false;
    for (size_t i = 0; i < steps.size(); ++i)
    {
        auto row = r.removeFromTop(rowH);
        const bool current = ! steps[i].done && ! currentFound;
        currentFound = currentFound || current;
        auto dot = row.removeFromLeft(44).withSizeKeepingCentre(40, 40).toFloat();
        if (steps[i].done)
            drawCheckCircle(g, dot, green);
        else
        {
            g.setColour(current ? accentDeep : panelRaised);
            g.fillEllipse(dot);
            g.setColour(current ? textPrimary : textDim);
            g.setFont(font(18.0f, true));
            g.drawText(juce::String((int) i + 1), dot, juce::Justification::centred);
        }
        row.removeFromLeft(20);
        row = row.withSizeKeepingCentre(row.getWidth(), 50);
        g.setColour(current || steps[i].done ? textPrimary : textDim);
        g.setFont(font(18.0f, true));
        g.drawText(steps[i].title, row.removeFromTop(26), juce::Justification::centredLeft, true);
        g.setColour(textDim);
        g.setFont(font(13.5f));
        g.drawText(steps[i].text, row, juce::Justification::centredLeft, true);
    }
}

} // namespace alignpro_plugin
