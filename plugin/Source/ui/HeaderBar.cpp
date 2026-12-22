#include "HeaderBar.h"

namespace alignpro_plugin {

using namespace theme;

// ---- IconButton ------------------------------------------------------------------------------

IconButton::IconButton(Icon icon, juce::String label)
    : juce::Button(label.isEmpty() ? juce::String("icon") : label), icon_(icon), label_(std::move(label))
{
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const float corner = juce::jmin(8.0f, r.getHeight() * 0.25f);
    const bool on = getToggleState();
    juce::Colour fill = on ? accentDeep.withAlpha(0.3f) : panelRaised;
    if (highlighted && isEnabled()) fill = fill.brighter(0.08f);
    if (down) fill = fill.darker(0.1f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, corner);
    g.setColour(on || hasKeyboardFocus(false) ? accent : borderLight);
    g.drawRoundedRectangle(r, corner, 1.0f);

    const auto colour = ! isEnabled() ? textFaint.withAlpha(0.6f) : on ? accent : textDim;
    auto area = getLocalBounds().toFloat();
    juce::Rectangle<float> iconArea;
    if (label_.isNotEmpty())
    {
        area.removeFromLeft(12.0f);
        iconArea = area.removeFromLeft(16.0f).withSizeKeepingCentre(16.0f, 16.0f);
        area.removeFromLeft(8.0f);
        g.setColour(on ? accent : textPrimary);
        g.setFont(font(14.0f, true));
        g.drawText(label_, area.toNearestInt(), juce::Justification::centredLeft);
    }
    else
        iconArea = area.withSizeKeepingCentre(16.0f, 16.0f);

    switch (icon_)
    {
        case Icon::Gear:         drawGearIcon(g, iconArea, colour); break;
        case Icon::Undo:         drawUndoIcon(g, iconArea, colour); break;
        case Icon::Sliders:      drawSlidersIcon(g, iconArea.reduced(1.0f), colour); break;
        case Icon::ChevronRight: drawChevron(g, iconArea, false, colour); break;   // drawChevron(false) points right
        case Icon::ChevronLeft:
        {
            g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi, iconArea.getCentreX(), iconArea.getCentreY()));
            drawChevron(g, iconArea, false, colour);
            break;
        }
        case Icon::Help:
            g.setColour(colour);
            g.setFont(font(16.0f, true));
            g.drawText("?", iconArea.expanded(4.0f).toNearestInt(), juce::Justification::centred);
            break;
    }
}

// ---- ThisTrackLabel --------------------------------------------------------------------------

void ThisTrackLabel::setTrackName(const juce::String& name, bool userNamed, const juce::String& source)
{
    name_ = name;
    userNamed_ = userNamed;
    source_ = source;
    juce::String tip = "This plugin instance sits on the track \"" + name + "\". ";
    if (source == "ara")        tip += "Name from DAW via ARA. ";
    else if (source == "host")  tip += "Name sent by the DAW. ";
    else if (source == "user")  tip += "Name typed by you (it wins over the DAW's). ";
    else                        tip += "Type a name: this DAW does not send track names. ";
    tip += "Click to rename; the name is saved with the session and shown in every instance.";
    setTooltip(tip);
    repaint();
}

void ThisTrackLabel::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    juce::Colour fill = panelRaised.darker(0.1f);
    if (highlighted) fill = fill.brighter(0.08f);
    if (down) fill = fill.darker(0.1f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(highlighted ? accent.withAlpha(0.7f) : borderLight);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);

    auto area = getLocalBounds().reduced(12, 0);
    g.setColour(textDim);
    g.setFont(font(10.0f, true).withExtraKerningFactor(0.12f));
    g.drawText("THIS TRACK", area.removeFromTop(area.getHeight() / 2).withTrimmedTop(6), juce::Justification::centredLeft);
    auto pencil = area.removeFromRight(16).withSizeKeepingCentre(14, 14).toFloat().translated(0.0f, -3.0f);
    drawPencilIcon(g, pencil, highlighted ? accent : textDim);
    area.removeFromRight(6);
    if (source_ == "default")
    {
        // no DAW name yet: an obvious "editable" hint instead of "Track 3"
        g.setColour(highlighted ? accent : textDim);
        g.setFont(font(14.0f).italicised());
        g.drawText("click to name this track", area.withTrimmedBottom(5), juce::Justification::centredLeft, true);
        return;
    }
    g.setColour(textPrimary);
    g.setFont(font(15.0f, true));
    g.drawText(name_, area.withTrimmedBottom(5), juce::Justification::centredLeft, true);
}

// ---- HeaderBar ---------------------------------------------------------------------------------

HeaderBar::HeaderBar()
{
    for (auto* c : std::initializer_list<juce::Component*> { &thisTrack, &undoButton, &advancedButton, &gearButton, &helpButton })
        addAndMakeVisible(c);
    undoButton.setEnabled(false);
    advancedButton.setTooltip("Show or hide manual controls: delay, polarity, reference, correction amount, phase and matrix views");
    gearButton.setTooltip("Presets, analysis settings, start over, license");
    helpButton.setTooltip("How to use AlignPro");
    thisTrack.setTrackName("Track", false);
}

void HeaderBar::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    // logo
    auto logo = r.removeFromLeft(320).reduced(14, 0);
    drawTargetIcon(g, logo.removeFromLeft(36).withSizeKeepingCentre(34, 34).toFloat(), accent, 2.0f);
    logo.removeFromLeft(12);
    g.setFont(font(22.0f, true).withExtraKerningFactor(0.05f));
    auto titleRow = logo.removeFromTop(logo.getHeight() / 2 + 8).withTrimmedTop(4);
    const int alignW = textWidth(g.getCurrentFont(), "ALIGN ");
    g.setColour(textPrimary);
    g.drawText("ALIGN", titleRow.removeFromLeft(alignW), juce::Justification::centredLeft);
    g.setColour(accent);
    g.drawText("PRO", titleRow, juce::Justification::centredLeft);
    g.setColour(textDim);
    g.setFont(font(10.0f, true).withExtraKerningFactor(0.12f));
    g.drawText("MIC PHASE & TIME ALIGNMENT", logo.withTrimmedBottom(6), juce::Justification::topLeft);

    g.setColour(border);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void HeaderBar::resized()
{
    const int h = 36;
    auto row = getLocalBounds().reduced(14, 0).withSizeKeepingCentre(getWidth() - 28, h);
    helpButton.setBounds(row.removeFromRight(h));
    row.removeFromRight(8);
    gearButton.setBounds(row.removeFromRight(h));
    row.removeFromRight(8);
    advancedButton.setBounds(row.removeFromRight(124));
    row.removeFromRight(8);
    undoButton.setBounds(row.removeFromRight(h));
    thisTrack.setBounds(344, (getHeight() - 42) / 2, 260, 42);
}

// ---- ViewTabs ----------------------------------------------------------------------------------

ViewTabs::ViewTabs(juce::StringArray titles)
{
    for (int i = 0; i < titles.size(); ++i)
    {
        auto* t = tabs_.add(new Tab(titles[i]));
        addAndMakeVisible(t);
        t->setRadioGroupId(3003);
        t->setClickingTogglesState(true);
        t->onClick = [this, i] { setSelected(i); };
    }
    if (! tabs_.isEmpty())
        tabs_[0]->setToggleState(true, juce::dontSendNotification);
}

void ViewTabs::setSelected(int idx, juce::NotificationType notify)
{
    if (idx < 0 || idx >= tabs_.size())
        return;
    selected_ = idx;
    for (int i = 0; i < tabs_.size(); ++i)
        tabs_[i]->setToggleState(i == idx, juce::dontSendNotification);
    if (notify != juce::dontSendNotification && onChange)
        onChange(idx);
    repaint();
}

void ViewTabs::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(panel);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(border);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);
}

void ViewTabs::resized()
{
    auto r = getLocalBounds().reduced(4);
    const int w = tabs_.isEmpty() ? 0 : r.getWidth() / tabs_.size();
    for (auto* t : tabs_)
        t->setBounds(r.removeFromLeft(w).reduced(2, 0));
}

void ViewTabs::Tab::paintButton(juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = getToggleState();
    if (on)
    {
        g.setColour(panelRaised);
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour(borderLight);
        g.drawRoundedRectangle(r, 6.0f, 1.0f);
        g.setColour(accent);
        g.fillRoundedRectangle(r.getX() + 10.0f, r.getBottom() - 3.0f, r.getWidth() - 20.0f, 2.5f, 1.2f);
    }
    else if (highlighted)
    {
        g.setColour(panelRaised.withAlpha(0.6f));
        g.fillRoundedRectangle(r, 6.0f);
    }
    g.setColour(on ? accent : textDim);
    g.setFont(font(12.0f, true).withExtraKerningFactor(0.1f));
    g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred);
}

} // namespace alignpro_plugin
