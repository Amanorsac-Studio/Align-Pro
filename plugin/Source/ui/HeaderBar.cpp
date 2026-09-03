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
    juce::Colour fill = panelRaised;
    if (highlighted) fill = fill.brighter(0.08f);
    if (down) fill = fill.darker(0.1f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, corner);
    g.setColour(borderLight);
    g.drawRoundedRectangle(r, corner, 1.0f);

    const auto colour = accent_ ? accent : textDim;
    auto area = getLocalBounds().toFloat();
    juce::Rectangle<float> iconArea;
    if (label_.isNotEmpty())
    {
        area.removeFromLeft(12.0f);
        iconArea = area.removeFromLeft(16.0f).withSizeKeepingCentre(16.0f, 16.0f);
        area.removeFromLeft(8.0f);
        g.setColour(textPrimary);
        g.setFont(font(14.0f, true));
        g.drawText(label_, area.toNearestInt(), juce::Justification::centredLeft);
    }
    else
        iconArea = area.withSizeKeepingCentre(16.0f, 16.0f);

    switch (icon_)
    {
        case Icon::Save:         drawDiskIcon(g, iconArea, colour); break;
        case Icon::Folder:       drawFolderIcon(g, iconArea, colour); break;
        case Icon::Gear:         drawGearIcon(g, iconArea, colour); break;
        case Icon::Reset:        drawResetIcon(g, iconArea, colour); break;
        case Icon::Undo:         drawUndoIcon(g, iconArea, isEnabled() ? colour : textFaint); break;
        case Icon::Target:       drawTargetIcon(g, iconArea, colour); break;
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
        case Icon::Plus:
            g.setColour(colour);
            g.drawLine(iconArea.getCentreX() - 5.0f, iconArea.getCentreY(), iconArea.getCentreX() + 5.0f, iconArea.getCentreY(), 1.8f);
            g.drawLine(iconArea.getCentreX(), iconArea.getCentreY() - 5.0f, iconArea.getCentreX(), iconArea.getCentreY() + 5.0f, 1.8f);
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
    for (auto* c : std::initializer_list<juce::Component*> { &thisTrack, &presetBox, &prevButton, &nextButton,
                                                            &resetButton, &undoButton, &saveButton, &presetsButton, &gearButton, &helpButton })
        addAndMakeVisible(c);
    undoButton.setTooltip("Undo last change (Ctrl+Z)");
    undoButton.setEnabled(false);
    presetBox.setTextWhenNothingSelected("Default");
    presetBox.setJustificationType(juce::Justification::centredLeft);
    presetBox.setTooltip("Preset: the parameter set of this instance (amount, lookahead, group sensitivity...).");
    prevButton.setTooltip("Previous preset");
    nextButton.setTooltip("Next preset");
    resetButton.setTooltip("Reset every parameter of this instance to its default");
    saveButton.setTooltip("Save the current parameters as a named preset");
    presetsButton.setTooltip("Load a preset or open the presets folder");
    gearButton.setTooltip("Settings: max delay / latency, group sensitivity, spectral correction, reset session");
    helpButton.setTooltip("How to use AlignPro");
    thisTrack.setTrackName("Track", false);
}

void HeaderBar::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    // logo
    auto logo = r.removeFromLeft(300).reduced(16, 0);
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
    auto r = getLocalBounds();
    const int h = 36;
    auto row = r.withSizeKeepingCentre(r.getWidth(), h);

    auto right = row.removeFromRight(360).withTrimmedRight(16);
    helpButton.setBounds(right.removeFromRight(h));
    right.removeFromRight(8);
    gearButton.setBounds(right.removeFromRight(h));
    right.removeFromRight(8);
    presetsButton.setBounds(right.removeFromRight(112));
    right.removeFromRight(8);
    saveButton.setBounds(right.removeFromRight(92));

    auto left = row.withTrimmedLeft(300);
    thisTrack.setBounds(left.removeFromLeft(250).withSizeKeepingCentre(250, 44));

    auto centre = juce::Rectangle<int>(590, row.getY(), 560, h).withSizeKeepingCentre(560, h);
    prevButton.setBounds(centre.removeFromLeft(h));
    centre.removeFromLeft(6);
    presetBox.setBounds(centre.removeFromLeft(260));
    centre.removeFromLeft(6);
    nextButton.setBounds(centre.removeFromLeft(h));
    centre.removeFromLeft(10);
    resetButton.setBounds(centre.removeFromLeft(h));
    centre.removeFromLeft(6);
    undoButton.setBounds(centre.removeFromLeft(h));
}

// ---- ModeTabs ----------------------------------------------------------------------------------

ModeTabs::ModeTabs()
{
    addAndMakeVisible(autoTab);
    addAndMakeVisible(manualTab);
    autoTab.setRadioGroupId(1001);
    manualTab.setRadioGroupId(1001);
    autoTab.setClickingTogglesState(true);
    manualTab.setClickingTogglesState(true);
    autoTab.setToggleState(true, juce::dontSendNotification);
    autoTab.onClick = [this] { setManual(false); if (onModeChanged) onModeChanged(false); };
    manualTab.onClick = [this] { setManual(true); if (onModeChanged) onModeChanged(true); };
    autoTab.setTooltip("AUTO: the analysis decides delay, polarity and phase correction for every mic.");
    manualTab.setTooltip("MANUAL: fine-tune delay, polarity and correction amount per mic.");
}

void ModeTabs::setManual(bool manual)
{
    manual_ = manual;
    autoTab.setToggleState(! manual, juce::dontSendNotification);
    manualTab.setToggleState(manual, juce::dontSendNotification);
    repaint();
}

void ModeTabs::paint(juce::Graphics&) {}

void ModeTabs::resized()
{
    auto r = getLocalBounds();
    const int w = (r.getWidth() - 12) / 2;
    autoTab.setBounds(r.removeFromLeft(w));
    r.removeFromLeft(12);
    manualTab.setBounds(r.removeFromLeft(w));
}

void ModeTabs::Tab::paintButton(juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = getToggleState();
    g.setColour(on ? panelRaised : (highlighted ? panel.brighter(0.05f) : panel));
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(on ? borderLight : border);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);
    if (on)
    {
        g.setColour(accent);
        g.fillRoundedRectangle(r.getX() + 12.0f, r.getBottom() - 3.0f, r.getWidth() - 24.0f, 3.0f, 1.5f);
    }
    auto area = getLocalBounds().reduced(18, 0);
    auto iconArea = area.removeFromLeft(30).withSizeKeepingCentre(26, 26).toFloat();
    const auto colour = on ? accent : textDim;
    if (target_)
        drawTargetIcon(g, iconArea, colour, 1.8f);
    else
        drawSlidersIcon(g, iconArea.reduced(2.0f), colour);
    area.removeFromLeft(14);
    auto top = area.removeFromTop(area.getHeight() / 2 + 2).withTrimmedTop(10);
    g.setColour(colour);
    g.setFont(font(20.0f, true).withExtraKerningFactor(0.06f));
    g.drawText(title_, top, juce::Justification::centredLeft);
    g.setColour(on ? textPrimary.withAlpha(0.8f) : textFaint);
    g.setFont(font(13.0f));
    g.drawText(subtitle_, area.withTrimmedBottom(8), juce::Justification::centredLeft);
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
