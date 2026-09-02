#include "RightPanels.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

// ---- SegmentToggle ---------------------------------------------------------------------------------

SegmentToggle::SegmentToggle(juce::String left, juce::String right)
    : left_(std::move(left)), right_(std::move(right))
{
    for (auto* b : { &left_, &right_ })
    {
        addAndMakeVisible(b);
        b->getProperties().set("style", "segment");
        b->setClickingTogglesState(true);
        b->setRadioGroupId(2002);
    }
    left_.setToggleState(true, juce::dontSendNotification);
    left_.onClick = [this] { if (onChange) onChange(false); };
    right_.onClick = [this] { if (onChange) onChange(true); };
}

void SegmentToggle::setRightSelected(bool right, juce::NotificationType notify)
{
    left_.setToggleState(! right, juce::dontSendNotification);
    right_.setToggleState(right, juce::dontSendNotification);
    if (notify != juce::dontSendNotification && onChange)
        onChange(right);
}

void SegmentToggle::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(background);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(border);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);
}

void SegmentToggle::resized()
{
    auto r = getLocalBounds().reduced(3);
    left_.setBounds(r.removeFromLeft(r.getWidth() / 2));
    right_.setBounds(r);
}

// ---- ControlPanel ---------------------------------------------------------------------------------

ControlPanel::ControlPanel(juce::RangedAudioParameter& amountParam)
    : PanelComponent("Phase Correction"), gauge(amountParam)
{
    addAndMakeVisible(gauge);
    addAndMakeVisible(modeToggle);
}

void ControlPanel::resized()
{
    auto r = contentArea().reduced(20, 0);
    modeToggle.setBounds(r.removeFromBottom(40).reduced(20, 0).translated(0, -14));
    gauge.setBounds(r.reduced(0, 4));
}

// ---- DelayOverridePanel -------------------------------------------------------------------------

DelayOverridePanel::DelayOverridePanel(UiState& state) : PanelComponent("Delay Override"), state_(state)
{
    addAndMakeVisible(trackLabel_);
    trackLabel_.setFont(font(15.0f, true));
    trackLabel_.setJustificationType(juce::Justification::centredLeft);
    trackLabel_.setColour(juce::Label::textColourId, textPrimary);

    addAndMakeVisible(valueBox_);
    valueBox_.setEditable(true, false, false);
    valueBox_.setFont(font(20.0f, true));
    valueBox_.setJustificationType(juce::Justification::centred);
    valueBox_.setColour(juce::Label::textColourId, textPrimary);
    valueBox_.setColour(juce::Label::backgroundColourId, background);
    valueBox_.setColour(juce::Label::outlineColourId, borderLight);
    valueBox_.setColour(juce::Label::backgroundWhenEditingColourId, panelRaised);
    valueBox_.setColour(juce::Label::textWhenEditingColourId, textPrimary);
    valueBox_.onTextChange = [this] { commitText(); };

    addAndMakeVisible(down_);
    addAndMakeVisible(up_);
    down_.onClick = [this] { nudge(-1.0); };
    up_.onClick = [this] { nudge(1.0); };

    addAndMakeVisible(units_);
    units_.addItem("ms", 1);
    units_.addItem("Samples", 2);
    units_.setSelectedId(1, juce::dontSendNotification);
    units_.onChange = [this]
    {
        state_.unitsSamples = units_.getSelectedId() == 2;
        refresh();
    };

    addAndMakeVisible(linkButton_);
    linkButton_.getProperties().set("style", "ghost");
    linkButton_.setClickingTogglesState(true);
    linkButton_.setTooltip("Link stereo channels (always on)");
    linkButton_.setToggleState(true, juce::dontSendNotification);
}

void DelayOverridePanel::resized()
{
    auto r = contentArea().reduced(16, 0);
    trackLabel_.setBounds(r.removeFromTop(24));
    r.removeFromTop(6);
    auto row = r.removeFromTop(40);
    down_.setBounds(row.removeFromLeft(36));
    row.removeFromLeft(6);
    up_.setBounds(row.removeFromRight(36));
    row.removeFromRight(6);
    valueBox_.setBounds(row);
    r.removeFromTop(8);
    auto row2 = r.removeFromTop(32);
    units_.setBounds(row2.removeFromLeft(120));
    linkButton_.setBounds(row2.removeFromRight(32));
}

double DelayOverridePanel::currentMs() const
{
    if (const auto* t = state_.selectedTrack())
        return t->alignment.delayMs;
    return 0.0;
}

void DelayOverridePanel::refresh()
{
    const auto* t = state_.selectedTrack();
    const bool editable = t != nullptr && ! t->isReference;
    trackLabel_.setText(t != nullptr ? juce::String(t->name) + (t->isReference ? " (REF)" : "") : juce::String("No track selected"),
                        juce::dontSendNotification);
    trackLabel_.setColour(juce::Label::textColourId, t != nullptr ? textPrimary : textFaint);
    if (t == nullptr)
        valueBox_.setText("--", juce::dontSendNotification);
    else if (state_.unitsSamples)
        valueBox_.setText(juce::String(t->alignment.delaySamples, 1) + " smp", juce::dontSendNotification);
    else
        valueBox_.setText(formatDelayMs(t->alignment.delayMs), juce::dontSendNotification);
    valueBox_.setEnabled(editable);
    down_.setEnabled(editable);
    up_.setEnabled(editable);
    units_.setSelectedId(state_.unitsSamples ? 2 : 1, juce::dontSendNotification);
    repaint();
}

void DelayOverridePanel::nudge(double direction)
{
    const auto* t = state_.selectedTrack();
    if (t == nullptr || t->isReference || ! onDelayChanged)
        return;
    const double sr = state_.analysis.sampleRate > 0.0 ? state_.analysis.sampleRate : 48000.0;
    const double stepMs = state_.unitsSamples ? 1000.0 / sr : 0.01;
    onDelayChanged(t->trackId, currentMs() + direction * stepMs);
}

void DelayOverridePanel::commitText()
{
    const auto* t = state_.selectedTrack();
    if (t == nullptr || t->isReference || ! onDelayChanged)
        return;
    const auto txt = valueBox_.getText().retainCharacters("0123456789.-+");
    if (txt.isEmpty())
    {
        refresh();
        return;
    }
    const double v = txt.getDoubleValue();
    const double sr = state_.analysis.sampleRate > 0.0 ? state_.analysis.sampleRate : 48000.0;
    onDelayChanged(t->trackId, state_.unitsSamples ? v * 1000.0 / sr : v);
}

void DelayOverridePanel::paintContent(juce::Graphics& g, juce::Rectangle<int>)
{
    // small diamond + link icons next to the units combo
    auto row = units_.getBounds();
    auto diamond = juce::Rectangle<float>(12.0f, 12.0f).withCentre({ (float) row.getRight() + 22.0f, (float) row.getCentreY() });
    juce::Path p;
    p.addQuadrilateral(diamond.getCentreX(), diamond.getY(), diamond.getRight(), diamond.getCentreY(),
                       diamond.getCentreX(), diamond.getBottom(), diamond.getX(), diamond.getCentreY());
    g.setColour(textDim);
    g.strokePath(p, juce::PathStrokeType(1.4f));
    drawLinkIcon(g, linkButton_.getBounds().toFloat().withSizeKeepingCentre(20.0f, 12.0f), linkButton_.getToggleState() ? accent : textDim);
}

// ---- ReferenceTrackPanel ----------------------------------------------------------------------

ReferenceTrackPanel::ReferenceTrackPanel(const UiState& state) : PanelComponent("Reference Track"), state_(state)
{
    addAndMakeVisible(combo_);
    combo_.setTextWhenNothingSelected("No group selected");
    combo_.onChange = [this]
    {
        const int idx = combo_.getSelectedItemIndex();
        if (idx >= 0 && idx < (int) ids_.size() && onReferenceChosen)
            onReferenceChosen(state_.selectedGroupIdx, ids_[(size_t) idx]);
    };
}

void ReferenceTrackPanel::resized()
{
    combo_.setBounds(contentArea().reduced(16, 0).removeFromTop(36));
}

void ReferenceTrackPanel::refresh()
{
    combo_.clear(juce::dontSendNotification);
    ids_.clear();
    const auto* g = state_.group(state_.selectedGroupIdx);
    if (g == nullptr)
    {
        combo_.setEnabled(false);
        return;
    }
    combo_.setEnabled(true);
    int sel = 0;
    for (int id : g->trackIds)
    {
        const bool isRef = id == g->referenceTrackId;
        combo_.addItem(state_.trackName(id) + (isRef ? " (REF)" : ""), (int) ids_.size() + 1);
        if (isRef)
            sel = (int) ids_.size() + 1;
        ids_.push_back(id);
    }
    combo_.setSelectedId(sel, juce::dontSendNotification);
}

// ---- PolarityPanel ----------------------------------------------------------------------------

PolarityPanel::PolarityPanel(const UiState& state) : PanelComponent("Polarity"), state_(state)
{
    addAndMakeVisible(button_);
    button_.setClickingTogglesState(false);
    button_.onClick = [this]
    {
        if (const auto* t = state_.selectedTrack(); t != nullptr && onToggled)
            onToggled(t->trackId, ! t->alignment.polarityInverted);
    };
}

void PolarityPanel::resized()
{
    button_.setBounds(contentArea().reduced(16, 0).removeFromTop(40));
}

void PolarityPanel::refresh()
{
    const auto* t = state_.selectedTrack();
    button_.setEnabled(t != nullptr);
    button_.setToggleState(t != nullptr && t->alignment.polarityInverted, juce::dontSendNotification);
    button_.repaint();
}

void PolarityPanel::PolarityButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    const bool on = getToggleState();
    auto fill = on ? accentDeep.withAlpha(0.3f) : panelRaised;
    if (highlighted) fill = fill.brighter(0.08f);
    if (down) fill = fill.darker(0.1f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, 8.0f);
    g.setColour(on ? accent : borderLight);
    g.drawRoundedRectangle(r, 8.0f, 1.0f);
    auto area = getLocalBounds();
    const auto colour = isEnabled() ? (on ? accent : textPrimary) : textFaint;
    g.setFont(font(14.0f, true));
    const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), "Invert Polarity");
    auto inner = area.withSizeKeepingCentre(w + 30, area.getHeight());
    drawPolarityGlyph(g, inner.removeFromLeft(20).withSizeKeepingCentre(18, 18).toFloat(), colour, 1.8f);
    inner.removeFromLeft(10);
    g.setColour(colour);
    g.drawText("Invert Polarity", inner, juce::Justification::centredLeft);
}

// ---- ListenPanel ------------------------------------------------------------------------------

ListenPanel::ListenPanel(juce::RangedAudioParameter& listenBeforeParam)
    : attachment_(listenBeforeParam, [this](float v) { toggle_.setRightSelected(v < 0.5f); }, nullptr)
{
    addAndMakeVisible(toggle_);
    addAndMakeVisible(icon_);
    toggle_.onChange = [this](bool after) { attachment_.setValueAsCompleteGesture(after ? 0.0f : 1.0f); };
    icon_.onClick = [this] { toggle_.setRightSelected(! toggle_.isRightSelected(), juce::sendNotification); };
    attachment_.sendInitialUpdate();
}

void ListenPanel::resized()
{
    auto r = getLocalBounds().reduced(16, 0);
    r.removeFromLeft(70);
    icon_.setBounds(r.removeFromRight(40).withSizeKeepingCentre(40, 40));
    r.removeFromRight(10);
    toggle_.setBounds(r.withSizeKeepingCentre(r.getWidth(), 40));
}

void ListenPanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced(16, 0).removeFromLeft(70);
    g.setColour(textDim);
    g.setFont(labelFont());
    g.drawText("LISTEN", r, juce::Justification::centredLeft);
}

// ---- StatusBar --------------------------------------------------------------------------------

StatusBar::StatusBar(juce::RangedAudioParameter& bypassParam)
    : attachment_(bypassParam, [this](float v) { bypass_.setToggleState(v > 0.5f, juce::dontSendNotification); }, nullptr)
{
    addAndMakeVisible(bypass_);
    bypass_.getProperties().set("style", "outline");
    bypass_.setClickingTogglesState(true);
    bypass_.onClick = [this] { attachment_.setValueAsCompleteGesture(bypass_.getToggleState() ? 1.0f : 0.0f); };
    attachment_.sendInitialUpdate();
}

void StatusBar::resized()
{
    bypass_.setBounds(getLocalBounds().reduced(16, 0).removeFromRight(130).withSizeKeepingCentre(130, 40));
}

void StatusBar::setStatus(juce::String line1, juce::String line2, bool ok)
{
    line1_ = std::move(line1);
    line2_ = std::move(line2);
    ok_ = ok;
    repaint();
}

void StatusBar::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced(16, 0);
    auto icon = r.removeFromLeft(30).withSizeKeepingCentre(24, 24).toFloat();
    if (ok_)
        drawCheckCircle(g, icon, green);
    else
    {
        g.setColour(textFaint);
        g.drawEllipse(icon.reduced(1.0f), 1.5f);
    }
    r.removeFromLeft(12);
    auto top = r.removeFromTop(r.getHeight() / 2).withTrimmedTop(16);
    g.setColour(textPrimary);
    g.setFont(font(15.0f, true));
    g.drawText(line1_, top, juce::Justification::centredLeft);
    g.setColour(textDim);
    g.setFont(font(12.0f));
    g.drawText(line2_, r.withTrimmedBottom(16), juce::Justification::centredLeft);
}

} // namespace alignpro_plugin
