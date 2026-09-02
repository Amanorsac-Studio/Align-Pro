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
        case Icon::Target:       drawTargetIcon(g, iconArea, colour); break;
        case Icon::Sliders:      drawSlidersIcon(g, iconArea.reduced(1.0f), colour); break;
        case Icon::ChevronLeft:  drawChevron(g, iconArea, false, colour); break;
        case Icon::ChevronRight:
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

// ---- HeaderBar ---------------------------------------------------------------------------------

HeaderBar::HeaderBar()
{
    for (auto* c : std::initializer_list<juce::Component*> { &presetBox, &prevButton, &nextButton, &abButton, &copyButton,
                                                            &resetButton, &saveButton, &presetsButton, &gearButton, &helpButton })
        addAndMakeVisible(c);
    abButton.getProperties().set("style", "outline");
    copyButton.getProperties().set("style", "outline");
    presetBox.setTextWhenNothingSelected("Default");
    presetBox.setJustificationType(juce::Justification::centredLeft);
}

void HeaderBar::paint(juce::Graphics& g)
{
    auto r = getLocalBounds();
    // logo
    auto logo = r.removeFromLeft(320).reduced(16, 0);
    drawTargetIcon(g, logo.removeFromLeft(36).withSizeKeepingCentre(34, 34).toFloat(), accent, 2.0f);
    logo.removeFromLeft(12);
    g.setFont(font(22.0f, true).withExtraKerningFactor(0.05f));
    auto titleRow = logo.removeFromTop(logo.getHeight() / 2 + 8).withTrimmedTop(4);
    const int alignW = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), "ALIGN ");
    g.setColour(textPrimary);
    g.drawText("ALIGN", titleRow.removeFromLeft(alignW), juce::Justification::centredLeft);
    g.setColour(accent);
    g.drawText("PRO", titleRow, juce::Justification::centredLeft);
    g.setColour(textDim);
    g.setFont(font(10.0f, true).withExtraKerningFactor(0.12f));
    g.drawText("MIC PHASE & TIME ALIGNMENT", logo.withTrimmedBottom(6), juce::Justification::topLeft);

    // A/B slot indicator dot on the A/B button
    auto ab = abButton.getBounds().toFloat();
    g.setColour(accent);
    g.setFont(font(10.0f, true));
    g.drawText(slotLabel_, ab.removeFromRight(16.0f).removeFromTop(14.0f).toNearestInt(), juce::Justification::centred);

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

    auto centre = row.withSizeKeepingCentre(620, h).translated(-40, 0);
    prevButton.setBounds(centre.removeFromLeft(h));
    centre.removeFromLeft(6);
    presetBox.setBounds(centre.removeFromLeft(260));
    centre.removeFromLeft(6);
    nextButton.setBounds(centre.removeFromLeft(h));
    centre.removeFromLeft(14);
    abButton.setBounds(centre.removeFromLeft(80));
    centre.removeFromLeft(6);
    copyButton.setBounds(centre.removeFromLeft(80));
    centre.removeFromLeft(6);
    resetButton.setBounds(centre.removeFromLeft(h));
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

} // namespace alignpro_plugin
