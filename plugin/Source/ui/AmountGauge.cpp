#include "AmountGauge.h"
#include "Theme.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

AmountGauge::AmountGauge(juce::RangedAudioParameter& param)
    : param_(param), attachment_(param, [this](float v) { setValue(v); }, nullptr)
{
    attachment_.sendInitialUpdate();
    setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
}

void AmountGauge::setValue(float percent)
{
    value_ = juce::jlimit(0.0f, 100.0f, percent);
    repaint();
}

void AmountGauge::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float size = juce::jmin(r.getWidth(), r.getHeight());
    auto sq = juce::Rectangle<float>(size, size).withCentre(r.getCentre());
    const float stroke = size * 0.075f;
    auto arcRect = sq.reduced(stroke * 0.5f + 4.0f);
    const float radius = arcRect.getWidth() * 0.5f;
    const float startAngle = juce::degreesToRadians(-135.0f);
    const float endAngle   = juce::degreesToRadians(135.0f);
    const float valueAngle = startAngle + (endAngle - startAngle) * value_ / 100.0f;
    const auto c = arcRect.getCentre();

    juce::Path track;
    track.addCentredArc(c.x, c.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour(panelRaised.brighter(0.15f));
    g.strokePath(track, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (value_ > 0.0f)
    {
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, radius, radius, 0.0f, startAngle, valueAngle, true);
        g.setColour(accent);
        g.strokePath(arc, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(accent.withAlpha(0.25f));
        g.strokePath(arc, juce::PathStrokeType(stroke + 6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // knob dot at the value angle
    {
        const float kx = c.x + std::sin(valueAngle) * radius;
        const float ky = c.y - std::cos(valueAngle) * radius;
        g.setColour(textPrimary);
        g.fillEllipse(juce::Rectangle<float>(stroke * 0.55f, stroke * 0.55f).withCentre({ kx, ky }));
    }

    g.setColour(textPrimary);
    g.setFont(font(size * 0.19f, true));
    auto centreArea = sq.withSizeKeepingCentre(size * 0.6f, size * 0.36f).toNearestInt();
    g.drawText(juce::String((int) std::lround(value_)) + " %", centreArea.removeFromTop(centreArea.getHeight() * 2 / 3), juce::Justification::centred);
    g.setColour(textDim);
    g.setFont(font(size * 0.085f));
    g.drawText("Amount", centreArea, juce::Justification::centred);

    g.setFont(font(11.0f));
    g.setColour(textDim);
    const float ly = c.y + radius * 0.72f + stroke;
    g.drawText("0 %", juce::Rectangle<int>((int) (c.x - radius * 0.72f) - 24, (int) ly, 48, 14), juce::Justification::centred);
    g.drawText("100 %", juce::Rectangle<int>((int) (c.x + radius * 0.72f) - 24, (int) ly, 48, 14), juce::Justification::centred);
}

void AmountGauge::mouseDown(const juce::MouseEvent&)
{
    dragStartValue_ = value_;
    attachment_.beginGesture();
}

void AmountGauge::mouseDrag(const juce::MouseEvent& e)
{
    const float delta = (float) -e.getDistanceFromDragStartY() * 0.5f;
    attachment_.setValueAsPartOfGesture(juce::jlimit(0.0f, 100.0f, dragStartValue_ + delta));
}

void AmountGauge::mouseUp(const juce::MouseEvent&) {
    attachment_.endGesture();
    if (onCommitted) onCommitted(value_);
}

void AmountGauge::mouseDoubleClick(const juce::MouseEvent&)
{
    attachment_.setValueAsCompleteGesture(param_.convertFrom0to1(param_.getDefaultValue()));
    if (onCommitted) onCommitted(value_);
}

void AmountGauge::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    attachment_.setValueAsCompleteGesture(juce::jlimit(0.0f, 100.0f, value_ + w.deltaY * 20.0f));
    if (onCommitted) onCommitted(value_);
}

} // namespace alignpro_plugin
