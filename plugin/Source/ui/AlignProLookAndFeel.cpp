#include "AlignProLookAndFeel.h"
#include "Theme.h"

namespace alignpro_plugin {

using namespace theme;

AlignProLookAndFeel::AlignProLookAndFeel()
{
    setColour(juce::ResizableWindow::backgroundColourId, background);
    setColour(juce::TextButton::buttonColourId, panelRaised);
    setColour(juce::TextButton::buttonOnColourId, accentDeep);
    setColour(juce::TextButton::textColourOffId, textPrimary);
    setColour(juce::TextButton::textColourOnId, textPrimary);
    setColour(juce::ComboBox::backgroundColourId, panelRaised);
    setColour(juce::ComboBox::textColourId, textPrimary);
    setColour(juce::ComboBox::outlineColourId, borderLight);
    setColour(juce::ComboBox::arrowColourId, textDim);
    setColour(juce::PopupMenu::backgroundColourId, panelRaised);
    setColour(juce::PopupMenu::textColourId, textPrimary);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accentDeep);
    setColour(juce::PopupMenu::highlightedTextColourId, textPrimary);
    setColour(juce::Label::textColourId, textPrimary);
    setColour(juce::TextEditor::backgroundColourId, panelRaised);
    setColour(juce::TextEditor::textColourId, textPrimary);
    setColour(juce::TextEditor::outlineColourId, borderLight);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::TextEditor::highlightColourId, accentDeep.withAlpha(0.5f));
    setColour(juce::CaretComponent::caretColourId, accent);
    setColour(juce::AlertWindow::backgroundColourId, panel);
    setColour(juce::AlertWindow::textColourId, textPrimary);
    setColour(juce::AlertWindow::outlineColourId, border);
    setColour(juce::TooltipWindow::backgroundColourId, panelRaised);
    setColour(juce::TooltipWindow::textColourId, textPrimary);
    setColour(juce::ScrollBar::thumbColourId, borderLight);
}

juce::String AlignProLookAndFeel::styleOf(const juce::Component& c)
{
    return c.getProperties().getWithDefault("style", "outline").toString();
}

juce::Font AlignProLookAndFeel::getTextButtonFont(juce::TextButton& b, int buttonHeight)
{
    const auto style = styleOf(b);
    if (style == "primary")
        return font(juce::jmin(20.0f, (float) buttonHeight * 0.42f), true).withExtraKerningFactor(0.06f);
    if (style == "icon")
        return font(juce::jmin(16.0f, (float) buttonHeight * 0.5f), true);
    return font(juce::jmin(14.0f, (float) buttonHeight * 0.5f), true);
}

void AlignProLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                               bool highlighted, bool down)
{
    const auto style = styleOf(b);
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const float corner = juce::jmin(8.0f, r.getHeight() * 0.25f);
    const bool on = b.getToggleState();

    if (style == "primary")
    {
        auto c = accentDeep;
        if (highlighted) c = c.brighter(0.1f);
        if (down) c = c.darker(0.15f);
        g.setColour(c);
        g.fillRoundedRectangle(r, corner);
        g.setColour(accent.withAlpha(0.6f));
        g.drawRoundedRectangle(r, corner, 1.0f);
    }
    else if (style == "ghost")
    {
        if (highlighted || down || on)
        {
            g.setColour(on ? accentDeep.withAlpha(0.35f) : panelRaised.brighter(down ? 0.15f : 0.05f));
            g.fillRoundedRectangle(r, corner);
        }
    }
    else if (style == "segment")
    {
        if (on)
        {
            g.setColour(accentDeep);
            g.fillRoundedRectangle(r, corner);
        }
        else if (highlighted)
        {
            g.setColour(panelRaised.brighter(0.1f));
            g.fillRoundedRectangle(r, corner);
        }
    }
    else // outline / icon
    {
        auto fill = on ? accentDeep.withAlpha(0.25f) : panelRaised;
        if (highlighted) fill = fill.brighter(0.08f);
        if (down) fill = fill.darker(0.1f);
        g.setColour(fill);
        g.fillRoundedRectangle(r, corner);
        g.setColour(on ? accent : borderLight);
        g.drawRoundedRectangle(r, corner, 1.0f);
    }
}

void AlignProLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const auto style = styleOf(b);
    g.setFont(getTextButtonFont(b, b.getHeight()));
    juce::Colour c = textPrimary;
    if (style == "segment")
        c = b.getToggleState() ? textPrimary : textDim;
    else if (style == "outline" && b.getToggleState())
        c = accent;
    else if (style == "ghost")
        c = b.getToggleState() ? accent : textDim;
    if (! b.isEnabled())
        c = c.withAlpha(0.4f);
    g.setColour(c);
    auto area = b.getLocalBounds();
    const int leftInset = (int) b.getProperties().getWithDefault("textInsetLeft", 0);
    area.removeFromLeft(leftInset);
    g.drawFittedText(b.getButtonText(), area.reduced(4, 0), juce::Justification::centred, 1);
}

juce::Font AlignProLookAndFeel::getComboBoxFont(juce::ComboBox& c)
{
    return font(juce::jmin(15.0f, (float) c.getHeight() * 0.48f), true);
}

void AlignProLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height).reduced(0.5f);
    const float corner = juce::jmin(8.0f, r.getHeight() * 0.25f);
    g.setColour(panelRaised);
    g.fillRoundedRectangle(r, corner);
    g.setColour(box.hasKeyboardFocus(true) ? accent : borderLight);
    g.drawRoundedRectangle(r, corner, 1.0f);
    auto arrow = r.removeFromRight((float) height * 0.9f).withSizeKeepingCentre(12.0f, 12.0f);
    drawChevron(g, arrow, true, textDim);
}

void AlignProLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(10, 1, box.getWidth() - 10 - (int) ((float) box.getHeight() * 0.9f), box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void AlignProLookAndFeel::drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int width, int height,
                                                             const juce::PopupMenu::Options&)
{
    auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height);
    g.setColour(panelRaised);
    g.fillRoundedRectangle(r, 6.0f);
    g.setColour(borderLight);
    g.drawRoundedRectangle(r.reduced(0.5f), 6.0f, 1.0f);
}

juce::Font AlignProLookAndFeel::getPopupMenuFont() { return font(14.0f); }

void AlignProLookAndFeel::getIdealPopupMenuItemSize(const juce::String& textPrimary, bool isSeparator, int, int& w, int& h)
{
    if (isSeparator)
    {
        w = 50;
        h = 9;
        return;
    }
    h = 26;
    w = juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), textPrimary) + 44;
}

void AlignProLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                                            bool hasSubMenu, const juce::String& textToDraw, const juce::String&,
                                            const juce::Drawable*, const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour(border);
        g.fillRect(area.reduced(8, 0).withSizeKeepingCentre(area.getWidth() - 16, 1));
        return;
    }
    auto r = area.reduced(4, 1);
    if (isHighlighted && isActive)
    {
        g.setColour(accentDeep);
        g.fillRoundedRectangle(r.toFloat(), 4.0f);
    }
    auto c = textColour != nullptr ? *textColour : textPrimary;
    if (! isActive) c = c.withAlpha(0.4f);
    g.setColour(c);
    g.setFont(getPopupMenuFont());
    auto textArea = r.reduced(10, 0);
    if (isTicked)
    {
        g.setColour(isHighlighted ? textPrimary : accent);
        g.fillEllipse(textArea.removeFromLeft(14).withSizeKeepingCentre(6, 6).toFloat());
        textArea.removeFromLeft(4);
        g.setColour(c);
    }
    else
        textArea.removeFromLeft(18);
    g.drawText(textToDraw, textArea, juce::Justification::centredLeft);
    if (hasSubMenu)
        drawChevron(g, r.removeFromRight(20).toFloat(), false, textDim);
}

void AlignProLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    g.fillAll(label.findColour(juce::Label::backgroundColourId));
    if (! label.isBeingEdited())
    {
        g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(label.isEnabled() ? 1.0f : 0.5f));
        g.setFont(label.getFont());
        g.drawFittedText(label.getText(), label.getBorderSize().subtractedFrom(label.getLocalBounds()),
                         label.getJustificationType(), 1, 1.0f);
    }
}

void AlignProLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour(panelRaised);
    g.fillRoundedRectangle(juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height), 6.0f);
}

void AlignProLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& te)
{
    g.setColour(te.hasKeyboardFocus(true) ? accent : borderLight);
    g.drawRoundedRectangle(juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height).reduced(0.5f), 6.0f, 1.0f);
}

} // namespace alignpro_plugin
