#include "Theme.h"
#include <cmath>

namespace alignpro_plugin {
namespace theme {

juce::Colour groupColour(int groupIndex)
{
    static const juce::Colour colours[] = { accent, purple, teal, amber };
    if (groupIndex < 0)
        return textFaint;
    return colours[(size_t) groupIndex % 4];
}

juce::Colour correlationColour(float v)
{
    v = juce::jlimit(-1.0f, 1.0f, v);
    if (v < 0.3f)
        return red.interpolatedWith(amber, (v + 1.0f) / 1.3f);
    return amber.interpolatedWith(green, (v - 0.3f) / 0.7f);
}

juce::Font font(float height, bool bold)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

juce::Font labelFont()
{
    return font(11.0f, true).withExtraKerningFactor(0.08f);
}

int textWidth(const juce::Font& f, const juce::String& s)
{
    return juce::GlyphArrangement::getStringWidthInt(f, s);
}

void drawPencilIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    auto e = r.reduced(r.getWidth() * 0.12f);
    // body of the pencil: a rotated rounded bar from bottom-left to top-right
    juce::Path body;
    body.addRoundedRectangle(-e.getWidth() * 0.55f, -e.getHeight() * 0.12f, e.getWidth() * 0.95f, e.getHeight() * 0.24f, 1.5f);
    body.applyTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::pi * 0.25f)
                            .translated(e.getCentreX() + e.getWidth() * 0.05f, e.getCentreY() - e.getHeight() * 0.05f));
    g.fillPath(body);
    // tip
    juce::Path tip;
    tip.addTriangle(e.getX(), e.getBottom(), e.getX() + e.getWidth() * 0.28f, e.getBottom() - e.getHeight() * 0.08f,
                    e.getX() + e.getWidth() * 0.08f, e.getBottom() - e.getHeight() * 0.28f);
    g.fillPath(tip);
}

void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float corner)
{
    g.setColour(fill);
    g.fillRoundedRectangle(r, corner);
    g.setColour(border);
    g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.0f);
}

void drawInfoCircle(juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour(textFaint);
    g.drawEllipse(r.reduced(0.75f), 1.2f);
    g.setFont(font(r.getHeight() * 0.7f, true));
    g.drawText("i", r, juce::Justification::centred);
}

juce::Rectangle<int> drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> panelBounds, const juce::String& title)
{
    auto row = panelBounds.removeFromTop(38);
    auto inner = row.reduced(16, 0);
    g.setColour(textDim);
    g.setFont(labelFont());
    const int w = juce::GlyphArrangement::getStringWidthInt(labelFont(), title.toUpperCase());
    g.drawText(title.toUpperCase(), inner.removeFromLeft(w + 2), juce::Justification::centredLeft);
    drawInfoCircle(g, inner.removeFromLeft(20).withSizeKeepingCentre(14, 14).toFloat());
    return panelBounds;
}

void drawTargetIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float stroke)
{
    g.setColour(colour);
    auto c = r.getCentre();
    const float R = r.getWidth() * 0.5f;
    g.drawEllipse(r.reduced(stroke), stroke);
    g.drawEllipse(juce::Rectangle<float>(R * 0.9f, R * 0.9f).withCentre(c), stroke);
    g.fillEllipse(juce::Rectangle<float>(R * 0.35f, R * 0.35f).withCentre(c));
    g.drawLine(c.x - R, c.y, c.x - R * 0.55f, c.y, stroke);
    g.drawLine(c.x + R * 0.55f, c.y, c.x + R, c.y, stroke);
    g.drawLine(c.x, c.y - R, c.x, c.y - R * 0.55f, stroke);
    g.drawLine(c.x, c.y + R * 0.55f, c.x, c.y + R, stroke);
}

void drawSlidersIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    const float rows[3] = { 0.2f, 0.5f, 0.8f };
    const float knobs[3] = { 0.65f, 0.3f, 0.75f };
    for (int i = 0; i < 3; ++i)
    {
        const float y = r.getY() + r.getHeight() * rows[i];
        g.drawLine(r.getX(), y, r.getRight(), y, 1.6f);
        const float x = r.getX() + r.getWidth() * knobs[i];
        g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre({ x, y }));
    }
}

void drawWaveGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    const int bars = 5;
    const float amps[bars] = { 0.35f, 0.7f, 1.0f, 0.55f, 0.3f };
    const float step = r.getWidth() / (float) bars;
    for (int i = 0; i < bars; ++i)
    {
        const float h = r.getHeight() * amps[i];
        const float x = r.getX() + step * ((float) i + 0.5f);
        g.drawLine(x, r.getCentreY() - h * 0.5f, x, r.getCentreY() + h * 0.5f, 1.8f);
    }
}

void drawPolarityGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float stroke)
{
    g.setColour(colour);
    auto e = r.reduced(r.getWidth() * 0.15f);
    g.drawEllipse(e, stroke);
    g.drawLine(e.getX() + e.getWidth() * 0.5f, r.getY(), e.getX() + e.getWidth() * 0.5f, r.getBottom(), stroke);
}

void drawChevron(juce::Graphics& g, juce::Rectangle<float> r, bool pointingDown, juce::Colour colour)
{
    juce::Path p;
    auto c = r.getCentre();
    const float w = r.getWidth() * 0.32f;
    if (pointingDown)
    {
        p.startNewSubPath(c.x - w, c.y - w * 0.5f);
        p.lineTo(c.x, c.y + w * 0.5f);
        p.lineTo(c.x + w, c.y - w * 0.5f);
    }
    else
    {
        p.startNewSubPath(c.x - w * 0.5f, c.y - w);
        p.lineTo(c.x + w * 0.5f, c.y);
        p.lineTo(c.x - w * 0.5f, c.y + w);
    }
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawGearIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    auto c = r.getCentre();
    const float R = r.getWidth() * 0.5f;
    juce::Path p;
    const int teeth = 8;
    for (int i = 0; i < teeth * 2; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / (float) (teeth * 2);
        const float rad = (i % 2 == 0) ? R : R * 0.72f;
        juce::Point<float> pt(c.x + std::sin(a) * rad, c.y - std::cos(a) * rad);
        if (i == 0) p.startNewSubPath(pt); else p.lineTo(pt);
    }
    p.closeSubPath();
    p.addEllipse(juce::Rectangle<float>(R * 0.7f, R * 0.7f).withCentre(c));
    p.setUsingNonZeroWinding(false);
    g.setColour(colour);
    g.fillPath(p);
}

void drawDiskIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    g.drawRoundedRectangle(r.reduced(1.0f), 2.0f, 1.5f);
    auto top = r.reduced(1.0f).removeFromTop(r.getHeight() * 0.38f).reduced(r.getWidth() * 0.22f, 0.0f);
    g.fillRect(top.withTrimmedTop(1.0f));
    auto bot = r.reduced(1.0f).removeFromBottom(r.getHeight() * 0.35f).reduced(r.getWidth() * 0.25f, 0.0f);
    g.drawRect(bot.withTrimmedBottom(1.0f), 1.2f);
}

void drawFolderIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    juce::Path p;
    const float tabW = r.getWidth() * 0.4f;
    p.startNewSubPath(r.getX(), r.getY() + 2.0f);
    p.lineTo(r.getX() + tabW, r.getY() + 2.0f);
    p.lineTo(r.getX() + tabW + 3.0f, r.getY() + 5.0f);
    p.lineTo(r.getRight(), r.getY() + 5.0f);
    p.lineTo(r.getRight(), r.getBottom() - 1.0f);
    p.lineTo(r.getX(), r.getBottom() - 1.0f);
    p.closeSubPath();
    g.strokePath(p, juce::PathStrokeType(1.5f));
}

void drawResetIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    juce::Path p;
    auto e = r.reduced(2.0f);
    p.addCentredArc(e.getCentreX(), e.getCentreY(), e.getWidth() * 0.5f, e.getHeight() * 0.5f, 0.0f,
                    0.6f, juce::MathConstants<float>::twoPi - 0.3f, true);
    g.strokePath(p, juce::PathStrokeType(1.6f));
    // arrow head at the start of the arc
    const float ax = e.getCentreX() + std::sin(0.6f) * e.getWidth() * 0.5f;
    const float ay = e.getCentreY() - std::cos(0.6f) * e.getHeight() * 0.5f;
    juce::Path head;
    head.addTriangle(ax - 3.5f, ay - 3.0f, ax + 3.0f, ay - 0.5f, ax - 1.5f, ay + 3.5f);
    g.fillPath(head);
}

void drawUndoIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    auto e = r.reduced(1.5f);
    // arc from the arrow head (left, slightly above centre) round the bottom to the right
    juce::Path p;
    const float cx = e.getCentreX(), cy = e.getCentreY() + 1.0f;
    const float rx = e.getWidth() * 0.42f, ry = e.getHeight() * 0.42f;
    p.addCentredArc(cx, cy, rx, ry, 0.0f, juce::MathConstants<float>::pi * 1.5f, juce::MathConstants<float>::pi * 0.5f + 0.35f, true);
    g.strokePath(p, juce::PathStrokeType(1.6f));
    // arrow head at the left end of the arc, pointing left / up
    const float ax = cx - rx, ay = cy;
    juce::Path head;
    head.addTriangle(ax - 3.5f, ay - 0.5f, ax + 2.5f, ay - 4.0f, ax + 2.5f, ay + 3.0f);
    g.fillPath(head);
}

void drawSpinner(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float angle)
{
    auto e = r.reduced(1.5f);
    g.setColour(colour.withAlpha(0.25f));
    g.drawEllipse(e, 2.0f);
    juce::Path p;
    p.addCentredArc(e.getCentreX(), e.getCentreY(), e.getWidth() * 0.5f, e.getHeight() * 0.5f, angle,
                    0.0f, juce::MathConstants<float>::pi * 0.7f, true);
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawCheckCircle(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    g.fillEllipse(r);
    juce::Path p;
    auto c = r.getCentre();
    const float s = r.getWidth() * 0.5f;
    p.startNewSubPath(c.x - s * 0.5f, c.y);
    p.lineTo(c.x - s * 0.12f, c.y + s * 0.4f);
    p.lineTo(c.x + s * 0.55f, c.y - s * 0.4f);
    g.setColour(background);
    g.strokePath(p, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void drawLinkIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    g.setColour(colour);
    auto a = r.removeFromLeft(r.getWidth() * 0.62f).reduced(0.0f, r.getHeight() * 0.25f);
    auto b = a.translated(r.getWidth() * 0.6f, 0.0f);
    g.drawRoundedRectangle(a, a.getHeight() * 0.5f, 1.4f);
    g.drawRoundedRectangle(b, b.getHeight() * 0.5f, 1.4f);
}

juce::String formatDelayMs(double ms, bool showPlus)
{
    juce::String s(ms, 2);
    if (showPlus && ms > 0.0005)
        s = "+" + s;
    return s + " ms";
}

void drawPlaceholder(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& text)
{
    g.setColour(textFaint);
    g.setFont(font(14.0f));
    g.drawText(text, area, juce::Justification::centred);
}

} // namespace theme

// ---- PanelComponent --------------------------------------------------------------------------

void PanelComponent::paint(juce::Graphics& g)
{
    theme::drawPanel(g, getLocalBounds().toFloat());
    auto titleRow = getLocalBounds().removeFromTop(38);
    auto content = theme::drawPanelTitle(g, getLocalBounds(), title_);
    paintTitleExtras(g, titleRow.reduced(16, 0));
    paintContent(g, content);
}

juce::Rectangle<int> PanelComponent::contentArea() const
{
    return getLocalBounds().withTrimmedTop(38);
}

juce::Rectangle<int> PanelComponent::titleHitArea() const
{
    const int w = theme::textWidth(theme::labelFont(), title_.toUpperCase());
    return juce::Rectangle<int>(16, 0, w + 2 + 20, 38);
}

juce::String PanelComponent::getTooltip()
{
    if (info_.isEmpty())
        return {};
    return titleHitArea().contains(getMouseXYRelative()) ? info_ : juce::String();
}

// ---- UiState ---------------------------------------------------------------------------------

const alignpro::TrackAnalysis* UiState::track(int trackId) const
{
    for (auto& t : analysis.tracks)
        if (t.trackId == trackId)
            return &t;
    return nullptr;
}

const alignpro::TrackGroup* UiState::group(int idx) const
{
    if (idx < 0 || idx >= (int) analysis.groups.size())
        return nullptr;
    return &analysis.groups[(size_t) idx];
}

juce::String UiState::trackName(int trackId) const
{
    for (auto& i : instances)
        if (i.id == trackId && i.name.isNotEmpty())
            return i.name;
    if (auto* t = track(trackId))
        if (! t->name.empty())
            return juce::String(t->name);
    return "Track " + juce::String(trackId);
}

bool UiState::isManualReference(int groupIdx) const
{
    return groupIdx >= 0 && groupIdx < (int) manualReference.size() && manualReference[(size_t) groupIdx];
}

std::vector<int> UiState::ungroupedIds() const
{
    std::vector<int> out;
    auto grouped = [this](int id)
    {
        for (auto& g : analysis.groups)
            for (int t : g.trackIds)
                if (t == id)
                    return true;
        return false;
    };
    for (auto& i : instances)
        if (! grouped(i.id))
            out.push_back(i.id);
    // analysed tracks whose instance is gone are dropped by the SessionBus; tracks that exist
    // only in the analysis (demo data) are listed too so nothing is hidden.
    for (auto& t : analysis.tracks)
    {
        bool known = false;
        for (auto& i : instances)
            known = known || i.id == t.trackId;
        if (! known && ! grouped(t.trackId))
            out.push_back(t.trackId);
    }
    return out;
}

juce::String UiState::groupName(int groupIdx) const
{
    const auto* g = group(groupIdx);
    if (g == nullptr)
        return {};
    return g->name.empty() ? "GROUP " + juce::String(groupIdx + 1) : juce::String(g->name).toUpperCase();
}

} // namespace alignpro_plugin
