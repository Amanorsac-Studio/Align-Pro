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
    right_.setToggleState(true, juce::dontSendNotification);
    left_.onClick = [this] { if (onChange) onChange(false); };
    right_.onClick = [this] { if (onChange) onChange(true); };
}

void SegmentToggle::setRightSelected(bool right)
{
    left_.setToggleState(! right, juce::dontSendNotification);
    right_.setToggleState(right, juce::dontSendNotification);
}

void SegmentToggle::setTooltips(const juce::String& left, const juce::String& right)
{
    left_.setTooltip(left);
    right_.setTooltip(right);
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

// ---- ResultPanel ----------------------------------------------------------------------------------

ResultPanel::ResultPanel()
{
    setTooltip("PHASE MATCH\nHow well the mics add up when they play together, averaged over all aligned mics.\n"
               "+1 = perfectly in phase, 0 = unrelated, -1 = cancelling each other out.\n"
               "Mics at different distances never reach +1; what matters is that it goes up.");
}

void ResultPanel::setContent(Content c)
{
    if (c == content_)
        return;
    content_ = std::move(c);
    if (content_.icon == Icon::Busy) startTimerHz(30);
    else stopTimer();
    repaint();
}

void ResultPanel::timerCallback()
{
    spin_ = std::fmod(spin_ + 0.25f, juce::MathConstants<float>::twoPi);
    repaint(0, 0, 70, getHeight());
}

void ResultPanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced(18, 0);
    auto icon = r.removeFromLeft(32).withSizeKeepingCentre(30, 30).toFloat();
    switch (content_.icon)
    {
        case Icon::Busy:    drawSpinner(g, icon, accent, spin_); break;
        case Icon::Good:    drawCheckCircle(g, icon, green); break;
        case Icon::Ready:   drawTargetIcon(g, icon, accent, 2.0f); break;
        case Icon::Idle:    drawTargetIcon(g, icon, textFaint, 2.0f); break;
        case Icon::Warning:
            g.setColour(amber);
            g.fillEllipse(icon);
            g.setColour(background);
            g.setFont(font(20.0f, true));
            g.drawText("!", icon, juce::Justification::centred);
            break;
    }
    r.removeFromLeft(16);

    if (content_.hasNumbers)
    {
        auto numbers = r.removeFromRight(250);
        g.setColour(border);
        g.fillRect(numbers.getX(), 16, 1, getHeight() - 32);
        numbers.removeFromLeft(20);
        g.setColour(textDim);
        g.setFont(labelFont());
        g.drawText("PHASE MATCH", numbers.removeFromTop(34).withTrimmedTop(14), juce::Justification::centredLeft);
        auto row = numbers.withTrimmedBottom(12);
        g.setFont(font(30.0f, true));
        g.setColour(waveBefore);
        g.drawText(juce::String(content_.before, 2), row.removeFromLeft(88), juce::Justification::centredLeft);
        const auto c = row.removeFromLeft(34).toFloat().getCentre().translated(-6.0f, 0.0f);
        g.setColour(textDim);
        g.drawArrow({ c.x - 10.0f, c.y, c.x + 10.0f, c.y }, 1.8f, 9.0f, 7.0f);
        g.setColour(correlationColour(content_.after));
        g.drawText(juce::String(content_.after, 2), row, juce::Justification::centredLeft);
        r.removeFromRight(12);
    }

    const bool bar = content_.progress >= 0.0f;
    auto text = r.withSizeKeepingCentre(r.getWidth(), bar ? 62 : 50);
    g.setColour(textPrimary);
    g.setFont(font(19.0f, true));
    g.drawText(content_.headline, text.removeFromTop(26), juce::Justification::centredLeft, true);
    g.setColour(textDim);
    g.setFont(font(13.5f));
    g.drawText(content_.detail, text.removeFromTop(22), juce::Justification::centredLeft, true);
    if (bar)
    {
        auto line = text.removeFromBottom(5).toFloat().withWidth((float) juce::jmin(360, r.getWidth()));
        g.setColour(panelRaised.brighter(0.15f));
        g.fillRoundedRectangle(line, 2.5f);
        g.setColour(accent);
        g.fillRoundedRectangle(line.withWidth(line.getWidth() * juce::jlimit(0.0f, 1.0f, content_.progress)), 2.5f);
    }
}

// ---- ComparePanel ---------------------------------------------------------------------------------

ComparePanel::ComparePanel()
{
    addAndMakeVisible(toggle_);
    toggle_.onChange = [this](bool after) { if (onListenChanged) onListenChanged(! after); };
    toggle_.setTooltips("Hear every track as it was recorded", "Hear every track aligned");
}

void ComparePanel::setState(bool before, bool available)
{
    toggle_.setRightSelected(! before);
    toggle_.setEnabled(available || before);
    if (before == before_ && available == available_)
        return;
    before_ = before;
    available_ = available;
    repaint();
}

void ComparePanel::resized()
{
    toggle_.setBounds(getLocalBounds().reduced(16, 0).removeFromRight(300).withSizeKeepingCentre(300, 44));
}

void ComparePanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced(18, 0).withTrimmedRight(320).withSizeKeepingCentre(getWidth() - 356, 44);
    r.setX(18);
    g.setColour(before_ ? amber : textPrimary);
    g.setFont(font(15.0f, true));
    g.drawText(before_ ? "You are hearing: before" : available_ ? "You are hearing: after" : "Compare",
               r.removeFromTop(22), juce::Justification::centredLeft, true);
    g.setColour(textDim);
    g.setFont(font(13.0f));
    g.drawText(before_ ? "All tracks play as recorded. Switch back to After when you are done."
                       : "Switches all tracks together. Mono makes the difference easiest to hear.",
               r, juce::Justification::centredLeft, true);
}

// ---- ControlPanel ---------------------------------------------------------------------------------

ControlPanel::ControlPanel(juce::RangedAudioParameter& amountParam)
    : PanelComponent("Phase Correction",
                     "PHASE CORRECTION\nAfter time and polarity are matched, AlignPro can also rotate the phase of "
                     "single frequency ranges. 0 % = time and polarity only, 100 % = full correction.\n"
                     "Changing it here changes every mic; each instance can still be automated by itself."),
      gauge(amountParam)
{
    addAndMakeVisible(gauge);
    gauge.setTooltip("Drag up or down, scroll, or double-click for the default");
}

void ControlPanel::resized()
{
    gauge.setBounds(contentArea().reduced(16, 0).withTrimmedBottom(30));
}

void ControlPanel::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour(textDim);
    g.setFont(font(12.0f));
    g.drawText("Applies to every mic", area.removeFromBottom(30).withTrimmedBottom(8), juce::Justification::centred);
}

// ---- InspectorPanel -------------------------------------------------------------------------------

InspectorPanel::InspectorPanel(UiState& state)
    : PanelComponent("Selected Track",
                     "SELECTED TRACK\nAdjust one mic by hand. Every change can be undone with Ctrl+Z."),
      state_(state)
{
    addAndMakeVisible(valueBox_);
    valueBox_.setTooltip("Delay of this mic. Positive = later, negative = earlier. Double-click to type a value.");
    valueBox_.setEditable(false, true, false);
    valueBox_.setFont(font(18.0f, true));
    valueBox_.setJustificationType(juce::Justification::centred);
    valueBox_.setColour(juce::Label::textColourId, textPrimary);
    valueBox_.setColour(juce::Label::backgroundColourId, background);
    valueBox_.setColour(juce::Label::backgroundWhenEditingColourId, panelRaised);
    valueBox_.setColour(juce::Label::textWhenEditingColourId, textPrimary);
    valueBox_.onTextChange = [this] { commitText(); };

    addAndMakeVisible(down_);
    addAndMakeVisible(up_);
    down_.onClick = [this] { nudge(-1.0); };
    up_.onClick = [this] { nudge(1.0); };
    down_.setRepeatSpeed(400, 120);
    up_.setRepeatSpeed(400, 120);

    addAndMakeVisible(units_);
    units_.setTooltip("Show the delay in milliseconds or samples");
    units_.onClick = [this] { state_.unitsSamples = ! state_.unitsSamples; refresh(); };

    addAndMakeVisible(polarity_);
    polarity_.setTooltip("Flip the polarity of this mic (lit = flipped). AlignPro sets it automatically.");
    polarity_.onClick = [this]
    {
        if (const auto* t = state_.selectedTrack(); t != nullptr && onPolarityToggled)
            onPolarityToggled(t->trackId, ! t->alignment.polarityInverted);
    };
    addAndMakeVisible(reference_);
    reference_.setTooltip("The reference stays where it is and the other mics of its group line up with it. "
                          "AlignPro picks the mic the sound reaches first.");
    reference_.onClick = [this]
    {
        if (const auto* t = state_.selectedTrack(); t != nullptr && onSetReference)
            onSetReference(t->groupIndex, t->trackId);
    };
}

void InspectorPanel::resized()
{
    auto r = contentArea().reduced(16, 0).withTrimmedTop(56);
    auto row = r.removeFromTop(38);
    down_.setBounds(row.removeFromLeft(34));
    row.removeFromLeft(5);
    units_.setBounds(row.removeFromRight(44));
    row.removeFromRight(5);
    up_.setBounds(row.removeFromRight(34));
    row.removeFromRight(5);
    valueBox_.setBounds(row);
    r.removeFromTop(10);
    polarity_.setBounds(r.removeFromTop(36));
    r.removeFromTop(8);
    reference_.setBounds(r.removeFromTop(36));
}

bool InspectorPanel::editable() const
{
    const auto* t = state_.selectedTrack();
    return t != nullptr && ! t->isReference && t->groupIndex >= 0;
}

void InspectorPanel::refresh()
{
    const auto* t = state_.selectedTrack();
    const bool can = editable();
    if (! valueBox_.isBeingEdited())
        valueBox_.setText(t == nullptr ? juce::String("--")
                              : state_.unitsSamples ? juce::String(t->alignment.delaySamples, 1)
                                                    : juce::String(t->alignment.delayMs, 2),
                          juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &valueBox_, &down_, &up_, &polarity_, &reference_ })
        c->setEnabled(can);
    units_.setButtonText(state_.unitsSamples ? "smp" : "ms");
    const auto step = state_.unitsSamples ? juce::String("1 sample") : juce::String("0.01 ms");
    down_.setTooltip("Earlier by " + step);
    up_.setTooltip("Later by " + step);
    const bool inverted = t != nullptr && t->alignment.polarityInverted;
    polarity_.setToggleState(inverted, juce::dontSendNotification);
    polarity_.setButtonText(inverted ? "Polarity flipped" : "Flip polarity");
    reference_.setButtonText(t != nullptr && t->isReference ? "This is the reference" : "Use as reference");
    repaint();
}

void InspectorPanel::nudge(double direction)
{
    if (! editable() || ! onDelayChanged)
        return;
    const auto* t = state_.selectedTrack();
    onDelayChanged(t->trackId, t->alignment.delayMs + direction * (state_.unitsSamples ? 1000.0 / sampleRate() : 0.01));
}

void InspectorPanel::commitText()
{
    const auto txt = valueBox_.getText().replaceCharacter(',', '.').retainCharacters("0123456789.-+");
    if (! editable() || ! onDelayChanged || ! txt.containsAnyOf("0123456789"))
    {
        refresh();
        return;
    }
    const double v = txt.getDoubleValue() * (state_.unitsSamples ? 1000.0 / sampleRate() : 1.0);
    onDelayChanged(state_.selectedTrackId, juce::jlimit(-100.0, 100.0, v));
}

void InspectorPanel::paintContent(juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.reduced(16, 0);
    const auto* t = state_.selectedTrack();
    const bool any = state_.selectedTrackId >= 0;
    g.setColour(any ? textPrimary : textFaint);
    g.setFont(font(16.0f, true));
    g.drawText(any ? state_.trackName(state_.selectedTrackId) : juce::String("No track selected"),
               r.removeFromTop(24), juce::Justification::centredLeft, true);
    juce::String line = "Click a track on the left";
    if (t != nullptr && t->isReference)
        line = "Reference of its group";
    else if (t != nullptr && t->groupIndex >= 0)
        line = "Phase match " + juce::String(t->alignment.correlationBefore, 2) + " before, "
             + juce::String(t->alignment.correlationAfter, 2) + " after";
    else if (any)
        line = "Not in a group, so not aligned";
    g.setColour(textDim);
    g.setFont(font(12.5f));
    g.drawText(line, r.removeFromTop(20), juce::Justification::centredLeft, true);
}

// ---- Toast --------------------------------------------------------------------------------------

Toast::Toast()
{
    setInterceptsMouseClicks(false, false);
    setVisible(false);
}

void Toast::show(const juce::String& text)
{
    text_ = text;
    shownAt_ = juce::Time::getMillisecondCounter();
    alpha_ = 1.0f;
    setVisible(true);
    toFront(false);
    startTimerHz(30);
    repaint();
}

void Toast::timerCallback()
{
    constexpr juce::uint32 kHoldMs = 1500, kFadeMs = 350;
    const auto elapsed = juce::Time::getMillisecondCounter() - shownAt_;
    if (elapsed < kHoldMs)
        return;
    alpha_ = 1.0f - (float) (elapsed - kHoldMs) / (float) kFadeMs;
    if (alpha_ <= 0.0f)
    {
        alpha_ = 0.0f;
        stopTimer();
        setVisible(false);
    }
    repaint();
}

void Toast::paint(juce::Graphics& g)
{
    if (text_.isEmpty() || alpha_ <= 0.0f)
        return;
    g.setFont(font(14.0f, true));
    const int w = textWidth(g.getCurrentFont(), text_) + 40;
    auto r = getLocalBounds().withSizeKeepingCentre(juce::jmin(w, getWidth()), 36).toFloat();
    g.setColour(panelRaised.withAlpha(0.96f * alpha_));
    g.fillRoundedRectangle(r, 18.0f);
    g.setColour(accent.withAlpha(0.7f * alpha_));
    g.drawRoundedRectangle(r.reduced(0.5f), 18.0f, 1.0f);
    g.setColour(textPrimary.withAlpha(alpha_));
    g.drawText(text_, r.toNearestInt(), juce::Justification::centred, true);
}

} // namespace alignpro_plugin
