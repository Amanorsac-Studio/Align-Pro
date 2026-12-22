#include "PluginEditor.h"
#include "ui/DemoAnalysis.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr int kMargin   = 14;
constexpr int kGap      = 10;
constexpr int kLeftW    = 320;
constexpr int kRightW   = 276;
constexpr int kHeaderH  = 58;
constexpr int kResultH  = 92;
constexpr int kBottomH  = 72;
constexpr int kViewTabsH = 36;
constexpr int kInspectorH = 250;

juce::RangedAudioParameter& param(juce::AudioProcessorValueTreeState& apvts, const char* id)
{
    auto* p = apvts.getParameter(id);
    jassert(p != nullptr);
    return *p;
}
} // namespace

// ---- AlignAllButton ------------------------------------------------------------------------------

void AlignProEditor::AlignAllButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced(0.5f);
    auto c = accentDeep;
    if (! isEnabled()) c = c.withAlpha(0.5f);
    if (highlighted) c = c.brighter(0.1f);
    if (down) c = c.darker(0.15f);
    g.setColour(c);
    g.fillRoundedRectangle(r, 10.0f);
    g.setColour(accent.withAlpha(0.7f));
    g.drawRoundedRectangle(r, 10.0f, 1.0f);
    g.setFont(font(22.0f, true).withExtraKerningFactor(0.08f));
    const int w = textWidth(g.getCurrentFont(), getButtonText());
    auto inner = getLocalBounds().withSizeKeepingCentre(w + 44, getHeight());
    drawTargetIcon(g, inner.removeFromLeft(28).withSizeKeepingCentre(26, 26).toFloat(), textPrimary, 2.0f);
    inner.removeFromLeft(16);
    g.setColour(textPrimary);
    g.drawText(getButtonText(), inner, juce::Justification::centredLeft);
}

// ---- editor --------------------------------------------------------------------------------------

AlignProEditor::AlignProEditor(AlignProProcessor& p)
    : juce::AudioProcessorEditor(&p),
      processor_(p),
      control_(param(p.apvts(), ParamIDs::amount)),
      licenseGate_(p.licenseClient())
{
    setLookAndFeel(&lookAndFeel_);
    state_.thisInstanceId = processor_.instanceId();

    addAndMakeVisible(content_);
    addChildComponent(licenseGate_);   // covers the whole editor; shown/hidden in updateStatus()
    content_.setSize(kDesignWidth, kDesignHeight);
    for (auto* c : std::initializer_list<juce::Component*> { &header_, &result_, &trackGroups_, &alignAll_, &viewTabs_,
                                                            &waveform_, &phase_, &matrix_, &compare_, &control_, &inspector_ })
        content_.addAndMakeVisible(c);
    content_.addChildComponent(toast_);   // on top of everything, shown transiently
    showCentreView(kWaveforms);
    setWantsKeyboardFocus(true);          // Ctrl+Z

    // ---- wiring ------------------------------------------------------------------------------
    alignAll_.setTooltip("Finds which mics belong together and lines each group up. Safe to press again at any time.");
    alignAll_.onClick = [this] { alignAll(); };
    header_.undoButton.onClick = [this] { undo(); };
    header_.advancedButton.onClick = [this] { setAdvanced(! state_.advanced); };
    compare_.onListenChanged = [this](bool before)
    {
        processor_.setSessionParameter(ParamIDs::listenBefore, before ? 1.0f : 0.0f);
        if (! before)   // "After" must always mean aligned, even if a host left bypass on
            processor_.setSessionParameter(ParamIDs::bypass, 0.0f);
        updateStatus();
        content_.repaint();
    };
    control_.gauge.onCommitted = [this](float) { applyAmountToSession(); };
    viewTabs_.onChange = [this](int idx) { showCentreView(idx); };
    trackGroups_.onTrackSelected = [this](int trackId, int groupIdx)
    {
        selectTrack(trackId, groupIdx);
    };
    auto setReference = [this](int groupIdx, int trackId)
    {
        if (busy()) return;
        SessionBus::get().setReference(groupIdx, trackId);
        toast("Reference: " + state_.trackName(trackId));
    };
    auto setPolarity = [this](int trackId, bool inv)
    {
        if (busy()) return;
        SessionBus::get().setPolarityOverride(trackId, inv);
        toast(inv ? "Polarity flipped" : "Polarity as recorded");
    };
    trackGroups_.onSetReference = setReference;
    trackGroups_.onMoveTrack = [this](int trackId, int groupIdx)
    {
        if (busy()) return;
        SessionBus::get().moveTrackToGroup(trackId, groupIdx);   // -1 = SessionBus::kNewGroup
        toast(groupIdx < 0 ? state_.trackName(trackId) + " moved to a new group"
                           : state_.trackName(trackId) + " moved to " + state_.groupName(groupIdx));
    };
    trackGroups_.onRemoveFromGroup = [this](int trackId)
    {
        if (busy()) return;
        SessionBus::get().removeTrackFromGroups(trackId);
        toast(state_.trackName(trackId) + " removed from its group");
    };
    trackGroups_.onPolarityToggled = setPolarity;
    trackGroups_.onAddGroup = [this] { if (! busy()) { SessionBus::get().addGroup(); toast("Group added"); } };
    trackGroups_.onRemoveGroup = [this](int groupIdx)
    {
        if (busy()) return;
        toast(state_.groupName(groupIdx) + " removed");
        SessionBus::get().removeGroup(groupIdx);
    };
    trackGroups_.onRenameGroup = [this](int groupIdx, juce::String name)
    {
        if (busy()) return;
        SessionBus::get().renameGroup(groupIdx, name.substring(0, 64).toStdString());
        toast("Group renamed: " + name);
    };
    trackGroups_.onRenameTrack = [this](int trackId, juce::String name) { renameTrack(trackId, name); toast("Renamed: " + name.trim()); };
    matrix_.onPairSelected = [this](int trackA, int)
    {
        const auto* t = state_.track(trackA);
        selectTrack(trackA, t != nullptr ? t->groupIndex : -1);
    };
    inspector_.onDelayChanged = [this](int trackId, double ms) { if (! busy()) SessionBus::get().setDelayOverride(trackId, ms); };
    inspector_.onSetReference = setReference;
    inspector_.onPolarityToggled = setPolarity;

    licenseGate_.onClose = [this]
    {
        manualGateOpen_ = false;
        content_.setVisible(true);
        licenseGate_.setVisible(false);
    };
    header_.thisTrack.onClick = [this] { promptRenameThisTrack(); };
    header_.gearButton.onClick = [this] { showSettingsMenu(); };
    header_.helpButton.onClick = [this] { showHelp(); };

    // ---- size / aspect ratio -------------------------------------------------------------------
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio((double) kDesignWidth / (double) kDesignHeight);
    setResizeLimits(832, 520, 2560, 1600);
    rememberUi_ = juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT", {}).isEmpty();
    int width = kDesignWidth;
    if (rememberUi_)
    {
        width = juce::jlimit(832, 2560, preferences()->getIntValue("width", kDesignWidth));
        state_.advanced = preferences()->getBoolValue("advanced", false);
    }
    setSize(width, juce::roundToInt((double) width * kDesignHeight / kDesignWidth));
    header_.advancedButton.setToggleState(state_.advanced, juce::dontSendNotification);
    layoutContent();

    SessionBus::get().addListener(this);
    pullAnalysis();
    // Deliberately wrong (matching updateLicenseGateVisibility()'s own "licensed" computation,
    // negated) so the first call below is guaranteed to apply rather than see licensed==wasLicensed_
    // and skip as a no-op.
    wasLicensed_ = ! (ALIGNPRO_FORCE_LICENSED || processor_.licenseClient().isLicensed());
    updateLicenseGateVisibility();
    startTimerHz(5);

    // Self-check for headless environments: render the demo analysis to a PNG and quit.
    if (processor_.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        const auto target = juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT", {});
        if (target.isNotEmpty())
            startScreenshotSelfCheck(juce::File(target));
    }
}

AlignProEditor::~AlignProEditor()
{
    // Order matters: no more timer ticks or bus notifications may reach a half-destroyed editor
    // (child panels with their own timers stop in their own destructors).
    stopTimer();
    SessionBus::get().removeListener(this);
    if (rememberUi_ && getWidth() > 0)
        preferences()->setValue("width", getWidth());
    setLookAndFeel(nullptr);
}

void AlignProEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
#if ALIGNPRO_FORCE_LICENSED
    // Unmistakable even in a screenshot with the product name/filename cropped out.
    g.setColour(red.withAlpha(0.9f));
    g.setFont(theme::font(11.0f, true));
    g.drawText("TEST BUILD - LICENSE ENFORCEMENT DISABLED - DO NOT DISTRIBUTE",
              getLocalBounds().removeFromBottom(14), juce::Justification::centred);
#endif
}

void AlignProEditor::resized()
{
    const float scale = (float) getWidth() / (float) kDesignWidth;
    content_.setTransform(juce::AffineTransform::scale(scale));
    // Not scaled with content_: the gate must stay legible (and its text editor usable) at every
    // window size, not shrink along with a 1536x1024-design canvas resized down to a small window.
    licenseGate_.setBounds(getLocalBounds());
}

bool AlignProEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)
        || key == juce::KeyPress('z', juce::ModifierKeys::ctrlModifier, 0))
    {
        undo();
        return true;
    }
    return false;
}

void AlignProEditor::mouseDown(const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void AlignProEditor::undo()
{
    auto& bus = SessionBus::get();
    if (! bus.canUndo())
    {
        toast("Nothing to undo");
        return;
    }
    const auto label = bus.undo();
    toast(label.isEmpty() ? juce::String("Undo not possible while analysing") : "Undo: " + label);
}

void AlignProEditor::showHelp()
{
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "How to use AlignPro",
        "1. Insert AlignPro on every mic that recorded the same source, for example the whole drum kit.\n\n"
        "2. Play about 10 seconds of a busy part. If your DAW runs AlignPro through ARA you can skip this: "
        "the audio is read straight from your clips.\n\n"
        "3. Press ALIGN ALL in any AlignPro window. Mics that hear the same source are put in a group and "
        "lined up with the mic the sound reached first.\n\n"
        "4. Switch between Before and After to compare. It changes every track at once.\n\n"
        "If a mic landed in the wrong group, drag it to the right one. Double-click a name to rename it, and use "
        "Ctrl+Z to undo.\n\n"
        "Advanced shows the manual controls: exact delay, polarity, reference mic and the amount of phase correction.\n\n"
        "AlignPro never edits the performance. Each mic only gets one fixed delay, a polarity setting and a "
        "phase correction.", {}, this);
}

void AlignProEditor::layoutContent()
{
    const bool adv = state_.advanced;
    header_.setBounds(0, 0, kDesignWidth, kHeaderH);

    const int top     = kHeaderH + kGap;
    const int bottomY = kDesignHeight - kMargin - kBottomH;
    const int columnsBottom = bottomY - kGap;
    trackGroups_.setBounds(kMargin, top, kLeftW, columnsBottom - top);
    alignAll_.setBounds(kMargin, bottomY, kLeftW, kBottomH);

    const int centreX = kMargin + kLeftW + kGap;
    const int wideW   = kDesignWidth - kMargin - centreX;
    const int centreW = adv ? wideW - kRightW - kGap : wideW;
    result_.setBounds(centreX, top, wideW, kResultH);
    compare_.setBounds(centreX, bottomY, wideW, kBottomH);

    int y = top + kResultH + kGap;
    const int rightX = kDesignWidth - kMargin - kRightW;
    inspector_.setBounds(rightX, y, kRightW, kInspectorH);
    control_.setBounds(rightX, y + kInspectorH + kGap, kRightW, columnsBottom - y - kInspectorH - kGap);
    if (adv)
    {
        viewTabs_.setBounds(centreX, y, centreW, kViewTabsH);
        y += kViewTabsH + kGap;
    }
    for (auto* v : std::initializer_list<juce::Component*> { &waveform_, &phase_, &matrix_ })
        v->setBounds(centreX, y, centreW, columnsBottom - y);
    for (auto* c : std::initializer_list<juce::Component*> { &viewTabs_, &inspector_, &control_ })
        c->setVisible(adv);
    toast_.setBounds(centreX, bottomY - 50, centreW, 44);
}

void AlignProEditor::showCentreView(int idx)
{
    waveform_.setVisible(idx == kWaveforms);
    phase_.setVisible(idx == kPhase);
    matrix_.setVisible(idx == kMatrix);
    if (viewTabs_.selected() != idx)
        viewTabs_.setSelected(idx, juce::dontSendNotification);
}

void AlignProEditor::setAdvanced(bool on)
{
    state_.advanced = on;
    header_.advancedButton.setToggleState(on, juce::dontSendNotification);
    if (! on)
        showCentreView(kWaveforms);
    if (rememberUi_)
        preferences()->setValue("advanced", on);
    layoutContent();
    refreshAll();
}

std::unique_ptr<juce::PropertiesFile> AlignProEditor::preferences()
{
    // Per computer, not per project: how someone likes the window is not part of a mix.
    // Opened when needed and saved when the returned object dies. Never keep it in a static: it
    // would be destroyed while the host unloads the plug-in, which can hang the host on exit.
    juce::PropertiesFile::Options o;
    o.millisecondsBeforeSaving = -1;
    return std::make_unique<juce::PropertiesFile>(
        AlignProProcessor::presetDirectory().getParentDirectory().getChildFile("ui.settings"), o);
}

bool AlignProEditor::busy()
{
    if (! SessionBus::get().isAnalysing())
        return false;
    toast("Still analysing. Try again in a moment.");
    return true;
}

void AlignProEditor::alignAll()
{
    if (busy())
        return;
    updateStatus();   // fresh capture status
    if (state_.instances.size() < 2)
        toast("Insert AlignPro on at least two mics first");
    else if (state_.readyCount < 2)
        toast(state_.araActive ? "No clips found on these tracks" : "Play the song for about 10 seconds first");
    else if (state_.listenSeconds < 2.0f)
        toast("Keep playing for a few more seconds");
    else
        processor_.alignAll();
    updateStatus();
}

void AlignProEditor::applyAmountToSession()
{
    const float amount = processor_.parameterValue(ParamIDs::amount);
    const bool spectral = processor_.parameterValue(ParamIDs::spectralEnabled) > 0.5f;
    processor_.setSessionParameter(ParamIDs::amount, amount);
    SessionBus::get().refreshMeasurements(spectral ? amount * 0.01f : 0.0f);
}

// ---- session -------------------------------------------------------------------------------------

void AlignProEditor::sessionAnalysisChanged() { pullAnalysis(); }

void AlignProEditor::sessionSettingsChanged()
{
    pullInstances();
    refreshAll();
}

void AlignProEditor::timerCallback()
{
    updateLicenseGateVisibility();
    if (SessionBus::get().version() != lastVersion_)
        pullAnalysis();
    updateStatus();
}

void AlignProEditor::updateLicenseGateVisibility()
{
    if (manualGateOpen_)
        return;   // "Manage license..." is showing the gate deliberately; onClose restores this

    // ALIGNPRO_FORCE_LICENSED: compile-time 0/1 constant (ALIGNPRO_TEST_BUILD_NO_LICENSE,
    // plugin/CMakeLists.txt) - never true in a normal build, so this reduces to the line below.
    const bool licensed = ALIGNPRO_FORCE_LICENSED || processor_.licenseClient().isLicensed();
    if (licensed == wasLicensed_)
        return;   // nothing changed since the last tick: skip the child-visibility churn

    content_.setVisible(licensed);
    licenseGate_.setVisible(! licensed);
    if (! licensed)
        licenseGate_.refresh();
    wasLicensed_ = licensed;
}

void AlignProEditor::showLicenseGateManually()
{
    manualGateOpen_ = true;
    content_.setVisible(false);
    licenseGate_.setVisible(true);
    licenseGate_.refresh();
}

void AlignProEditor::pullInstances()
{
    state_.instances.clear();
    for (const auto& i : SessionBus::get().instances())
        state_.instances.push_back({ i.id, juce::String(i.name) });
    header_.thisTrack.setTrackName(processor_.trackName(), processor_.isUserNamed(), processor_.hostNameSource());
}

void AlignProEditor::pullAnalysis()
{
    auto& bus = SessionBus::get();
    lastVersion_ = bus.version();
    state_.analysis = bus.getAnalysis();
    state_.manualReference = bus.manualReferenceFlags();
    state_.silentIds = bus.tracksWithoutAudio();
    pullInstances();

    // keep the selection valid; default to the first non-reference track of the first group
    const auto* selected = state_.selectedTrack();
    const bool emptyGroupSelected = state_.selectedTrackId < 0 && state_.group(state_.selectedGroupIdx) != nullptr;
    if (selected == nullptr && ! emptyGroupSelected
        && ! (state_.hasInstance(state_.selectedTrackId) && state_.selectedGroupIdx < 0 && ! state_.analysis.groups.empty() && ! wasAnalysing_))
    {
        state_.selectedTrackId = -1;
        state_.selectedGroupIdx = -1;
        if (! state_.analysis.groups.empty())
        {
            state_.selectedGroupIdx = 0;
            const auto& g = state_.analysis.groups.front();
            for (int id : g.trackIds)
                if (id != g.referenceTrackId) { state_.selectedTrackId = id; break; }
            if (state_.selectedTrackId < 0 && ! g.trackIds.empty())
                state_.selectedTrackId = g.trackIds.front();
        }
    }
    else if (selected != nullptr)
        state_.selectedGroupIdx = selected->groupIndex;
    refreshAll();
}

void AlignProEditor::selectTrack(int trackId, int groupIdx)
{
    state_.selectedTrackId = trackId;
    state_.selectedGroupIdx = groupIdx;
    refreshAll();
}

void AlignProEditor::refreshAll()
{
    trackGroups_.refresh();
    inspector_.refresh();
    waveform_.refresh();
    updateStatus();
    content_.repaint();
}

void AlignProEditor::updateStatus()
{
    auto& bus = SessionBus::get();
    const bool analysing = bus.isAnalysing();
    alignAll_.setEnabled(! analysing);
    alignAll_.setButtonText(analysing ? "ANALYSING..." : "ALIGN ALL");
    header_.undoButton.setEnabled(bus.canUndo() && ! analysing);
    header_.undoButton.setTooltip(bus.canUndo() ? "Undo " + bus.undoLabel() + " (Ctrl+Z)" : juce::String("Nothing to undo"));

    int ready = 0;
    float shortest = -1.0f;
    bool anyLive = false;
    for (const auto& entry : bus.captureStatus())
    {
        const auto& st = entry.second;
        anyLive = anyLive || ! st.ara;
        if (! st.hasSignal)
            continue;
        ++ready;
        shortest = shortest < 0.0f ? st.seconds : juce::jmin(shortest, st.seconds);
    }
    const bool ara = ! anyLive && ! state_.instances.empty();
    const float seconds = juce::jmax(0.0f, shortest);
    if (ready != state_.readyCount || ara != state_.araActive || std::abs(seconds - state_.listenSeconds) > 0.05f)
    {
        state_.readyCount = ready;
        state_.araActive = ara;
        state_.listenSeconds = seconds;
        if (! state_.hasAnalysis())
            waveform_.repaint();
    }
    const bool before = processor_.parameterValue(ParamIDs::listenBefore) > 0.5f || processor_.parameterValue(ParamIDs::bypass) > 0.5f;
    if (before != state_.listenBefore)
    {
        state_.listenBefore = before;
        waveform_.repaint();
    }
    compare_.setState(before, ! state_.analysis.groups.empty());
    wasAnalysing_ = analysing;
    updateResult(analysing);
}

void AlignProEditor::updateResult(bool analysing)
{
    using Icon = ResultPanel::Icon;
    ResultPanel::Content c;
    const auto& a = state_.analysis;
    const int n = (int) state_.instances.size();
    // "A", "A and B" or "A, B and 2 more"
    auto names = [this](const std::vector<int>& ids)
    {
        if (ids.size() == 1) return state_.trackName(ids[0]);
        if (ids.size() == 2) return state_.trackName(ids[0]) + " and " + state_.trackName(ids[1]);
        return state_.trackName(ids[0]) + ", " + state_.trackName(ids[1]) + " and " + juce::String((int) ids.size() - 2) + " more";
    };

    if (analysing)
    {
        c.icon = Icon::Busy;
        c.headline = "Analysing " + juce::String(n) + (n == 1 ? " track" : " tracks");
        c.detail = "Finding which mics belong together, then matching time, polarity and phase.";
    }
    else if (! state_.hasAnalysis())
    {
        if (n < 2)
        {
            c.headline = "Add AlignPro to your other mics";
            c.detail = "This is the only track so far. It needs at least two mics of the same source.";
        }
        else if (state_.araActive)
        {
            c.icon = state_.readyCount >= 2 ? Icon::Ready : Icon::Idle;
            c.headline = state_.readyCount >= 2 ? "Ready to align " + juce::String(state_.readyCount) + " tracks" : juce::String("No clips found yet");
            c.detail = state_.readyCount >= 2 ? "Press ALIGN ALL. You do not need to play the song first."
                                              : "Put audio clips on the tracks that have AlignPro inserted.";
        }
        else if (state_.readyCount < 2 || state_.listenSeconds < 9.0f)
        {
            const bool started = state_.readyCount > 0;
            c.icon = Icon::Idle;
            c.headline = started ? "Listening... keep playing" : "Press play in your DAW";
            c.detail = started ? "Heard " + juce::String((int) state_.listenSeconds) + " of 10 seconds from " + juce::String(state_.readyCount)
                                     + " of " + juce::String(n) + " tracks."
                               : "AlignPro needs about 10 seconds of a busy part to compare the mics.";
            c.progress = started ? state_.listenSeconds / 10.0f : 0.0f;
        }
        else
        {
            c.icon = Icon::Ready;
            c.headline = "Ready to align " + juce::String(state_.readyCount) + " tracks";
            c.detail = "Press ALIGN ALL.";
        }
    }
    else
    {
        std::vector<int> added, silent, weak;
        int aligned = 0, alone = 0;
        // (the demo session of screenshot runs contains none of the real instances)
        const bool live = std::any_of(a.tracks.begin(), a.tracks.end(), [this](auto& t) { return state_.hasInstance(t.trackId); });
        for (const auto& i : state_.instances)
            if (live && state_.track(i.id) == nullptr)
                added.push_back(i.id);
        for (const auto& t : a.tracks)
        {
            if (state_.isSilent(t.trackId)) silent.push_back(t.trackId);
            else if (t.groupIndex < 0) ++alone;
            else if (! t.isReference)
            {
                ++aligned;
                if (t.alignment.correlationAfter < 0.3f) weak.push_back(t.trackId);
            }
        }
        c.hasNumbers = aligned > 0;
        c.before = a.globalCorrelationBefore;
        c.after  = a.globalCorrelationAfter;
        c.icon   = Icon::Good;
        if (aligned == 0)
        {
            c.icon = Icon::Warning;
            c.headline = "No related mics found";
            c.detail = "These tracks do not seem to share a source, so nothing was changed.";
        }
        else
        {
            c.headline = juce::String(aligned) + (aligned == 1 ? " mic" : " mics") + " lined up in "
                       + juce::String((int) a.groups.size()) + (a.groups.size() == 1 ? " group" : " groups");
            c.detail = c.after - c.before < 0.03f ? "They were already close, so expect a small difference."
                                                  : "Use Before and After below to hear the difference.";
        }
        if (! added.empty())
        {
            c.icon = Icon::Warning;
            c.detail = names(added) + (added.size() == 1 ? " is" : " are") + " new. Press ALIGN ALL to include "
                     + (added.size() == 1 ? "it." : "them.");
        }
        else if (! silent.empty())
        {
            c.icon = Icon::Warning;
            c.detail = "No audio from " + names(silent) + (state_.araActive ? ". Check the clips, then align again."
                                                                            : ". Play a part where they are active, then align again.");
        }
        else if (! weak.empty())
        {
            c.icon = Icon::Warning;
            c.detail = names(weak) + (weak.size() == 1 ? " still matches poorly. Is it in the right group?"
                                                       : " still match poorly. Are they in the right group?");
        }
        else if (alone > 0 && aligned > 0)
            c.detail = juce::String(alone) + (alone == 1 ? " track matches nothing else and was left as it is."
                                                         : " tracks match nothing else and were left as they are.");
    }
    result_.setContent(std::move(c));
}

void AlignProEditor::loadDemoAnalysis()
{
    SessionBus::get().setAnalysis(makeDemoAnalysis(processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : 48000.0));
    pullAnalysis();
}

// ---- names ---------------------------------------------------------------------------------------

void AlignProEditor::renameTrack(int trackId, const juce::String& name)
{
    if (trackId == processor_.instanceId())
        processor_.setUserTrackName(name.substring(0, 64));
    else
        SessionBus::get().setInstanceName(trackId, name.trim().substring(0, 64).toStdString(), true);
}

void AlignProEditor::promptRenameThisTrack()
{
    auto* w = new juce::AlertWindow("Rename this track",
                                    "Name of the track this AlignPro instance is inserted on (e.g. \"Kick In\"). "
                                    "It is saved with the session and shown in every instance.",
                                    juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", processor_.trackName());
    w->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<AlignProEditor> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int result)
    {
        if (safe != nullptr && result == 1)
            safe->renameTrack(safe->processor_.instanceId(), w->getTextEditorContents("name"));
    }), true);
}

// ---- menus / presets -----------------------------------------------------------------------------

void AlignProEditor::showSettingsMenu()
{
    const float lookNow = processor_.parameterValue(ParamIDs::lookaheadMs);
    const float sensNow = processor_.parameterValue(ParamIDs::groupSensitivity);
    const bool spectral = processor_.parameterValue(ParamIDs::spectralEnabled) > 0.5f;

    juce::PopupMenu presets;
    const auto& factory = AlignProProcessor::factoryPresets();
    for (size_t i = 0; i < factory.size(); ++i)
        presets.addItem(1000 + (int) i, factory[i].name, true, processor_.currentPresetName() == factory[i].name);
    const auto names = processor_.presetNames();
    if (! names.isEmpty())
        presets.addSectionHeader("Your presets");
    for (int i = 0; i < names.size(); ++i)
        presets.addItem(2000 + i, names[i], true, names[i] == processor_.currentPresetName());
    presets.addSeparator();
    presets.addItem(4, "Save preset...");
    presets.addItem(5, "Open presets folder");

    juce::PopupMenu look;
    for (int ms : { 5, 10, 20, 50, 100 })
        look.addItem(100 + ms, juce::String(ms) + " ms (mics up to " + juce::String(ms * 0.343, 1) + " m apart)", true,
                     (int) std::lround(lookNow) == ms);
    juce::PopupMenu sens;
    sens.addItem(230, "Loose: larger groups", true, std::abs(sensNow - 0.30f) < 0.05f);
    sens.addItem(245, "Normal", true, std::abs(sensNow - 0.45f) < 0.05f);
    sens.addItem(260, "Strict: smaller groups", true, std::abs(sensNow - 0.60f) < 0.05f);

    juce::PopupMenu m;
    m.addSubMenu("Presets", presets);
    m.addSeparator();
    m.addSectionHeader("Analysis (used by the next ALIGN ALL)");
    // in ARA the search always covers at least 40 ms and adds no latency
    m.addSubMenu(state_.araActive ? "Longest delay" : "Longest delay (adds this much latency)", look);
    m.addSubMenu("Grouping", sens);
    m.addItem(3, "Phase correction per frequency", true, spectral);
    m.addSeparator();
    m.addItem(1, "Reset settings");
    m.addItem(2, "Start over: remove all alignment", state_.hasAnalysis() && ! SessionBus::get().isAnalysing());
    m.addSeparator();
    m.addItem(6, "Manage license...");

    juce::Component::SafePointer<AlignProEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&header_.gearButton), [safe, names, spectral](int r)
    {
        if (safe == nullptr || r == 0)
            return;
        auto& p = safe->processor_;
        if (r == 1)
        {
            p.resetToDefaults();
            safe->applyAmountToSession();
            safe->toast("Settings reset");
        }
        else if (r == 2)
        {
            SessionBus::get().resetSession();
            safe->toast("All tracks play as recorded");
        }
        else if (r == 3)
        {
            p.setSessionParameter(ParamIDs::spectralEnabled, spectral ? 0.0f : 1.0f);
            safe->applyAmountToSession();
        }
        else if (r == 4) safe->promptSavePreset();
        else if (r == 5)
        {
            AlignProProcessor::presetDirectory().createDirectory();
            AlignProProcessor::presetDirectory().revealToUser();
        }
        else if (r == 6) safe->showLicenseGateManually();
        else if (r >= 2000 && r - 2000 < names.size())
        {
            if (p.loadPreset(names[r - 2000])) { safe->applyAmountToSession(); safe->toast("Preset: " + names[r - 2000]); }
            else safe->toast("This preset could not be read");
        }
        else if (r >= 1000 && r < 2000)
        {
            p.loadFactoryPreset(r - 1000);
            safe->applyAmountToSession();
            safe->toast("Preset: " + p.currentPresetName());
        }
        else if (r >= 200 && r < 300) p.setSessionParameter(ParamIDs::groupSensitivity, (float) (r - 200) / 100.0f);
        else if (r >= 100 && r <= 200) p.setSessionParameter(ParamIDs::lookaheadMs, (float) (r - 100));
    });
}

void AlignProEditor::promptSavePreset()
{
    auto* w = new juce::AlertWindow("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    bool isFactory = false;
    for (const auto& fp : AlignProProcessor::factoryPresets())
        isFactory = isFactory || processor_.currentPresetName() == fp.name;
    w->addTextEditor("name", isFactory ? juce::String("My Preset") : processor_.currentPresetName());
    w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<AlignProEditor> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w](int result)
    {
        if (safe != nullptr && result == 1)
        {
            const auto name = w->getTextEditorContents("name").trim().substring(0, 64);
            safe->toast(safe->processor_.savePreset(name) ? "Saved preset: " + name : juce::String("The preset could not be saved"));
        }
    }), true);
}

// ---- screenshot self-check -----------------------------------------------------------------------

bool AlignProEditor::saveSnapshot(const juce::File& pngFile)
{
    auto image = createComponentSnapshot(getLocalBounds(), true, 1.0f);
    pngFile.getParentDirectory().createDirectory();
    pngFile.deleteFile();
    juce::FileOutputStream out(pngFile);
    if (! out.openedOk())
        return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream(image, out);
}

void AlignProEditor::startScreenshotSelfCheck(const juce::File& target)
{
    juce::Component::SafePointer<AlignProEditor> safe(this);
    juce::Timer::callAfterDelay(500, [safe, target]
    {
        if (safe == nullptr)
            return;
        // This instance is shown ungrouped / not analysed next to the demo. By default it keeps
        // its "Track N" name so the THIS TRACK placeholder is visible; ALIGNPRO_SCREENSHOT_NAMED
        // gives it a user name instead.
        if (juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_NAMED", {}).isNotEmpty())
            safe->processor_.setUserTrackName("Tom 1");
        // ALIGNPRO_SCREENSHOT_UNLOCK: cosmetic-only override so a screenshot can show the actual
        // editor instead of the license activation gate on a machine with no cached proof. Does
        // not touch licenseClient_/isLicensed() or the audio path - purely what this frame draws.
        if (juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_UNLOCK", {}).isNotEmpty())
        {
            safe->manualGateOpen_ = true;   // stop the poll timer from re-hiding content_
            safe->content_.setVisible(true);
            safe->licenseGate_.setVisible(false);
        }
        // ALIGNPRO_SCREENSHOT_EMPTY: first-run view instead of the demo; _ADVANCED, _BEFORE, _WIDTH
        auto env = [](const char* name) { return juce::SystemStats::getEnvironmentVariable(name, {}); };
        if (env("ALIGNPRO_SCREENSHOT_EMPTY").isEmpty())
            safe->loadDemoAnalysis();
        safe->setAdvanced(env("ALIGNPRO_SCREENSHOT_ADVANCED").isNotEmpty());
        safe->processor_.setSessionParameter(ParamIDs::listenBefore, env("ALIGNPRO_SCREENSHOT_BEFORE").isNotEmpty() ? 1.0f : 0.0f);
        if (const int w = env("ALIGNPRO_SCREENSHOT_WIDTH").getIntValue(); w > 0)
            safe->setSize(w, w * kDesignHeight / kDesignWidth);
        if (juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_TOAST", {}).isNotEmpty())
            safe->toast("Reference: Kick In");
        const auto tab = juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_TAB", {}).toLowerCase();
        if (tab == "matrix") safe->showCentreView(kMatrix);
        else if (tab == "phase") safe->showCentreView(kPhase);
        else safe->showCentreView(kWaveforms);
        if (juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_ZOOM", {}).isNotEmpty())
            safe->waveform_.setZoomed(true);
        juce::Timer::callAfterDelay(400, [safe, target]
        {
            if (safe == nullptr)
                return;
            // ALIGNPRO_SCREENSHOT_PLACEHOLDER: render the header as a fresh, un-named instance
            // (the Standalone restores a previously saved user name otherwise).
            if (juce::SystemStats::getEnvironmentVariable("ALIGNPRO_SCREENSHOT_PLACEHOLDER", {}).isNotEmpty())
                safe->header_.thisTrack.setTrackName("Track 1", false, "default");
            safe->saveSnapshot(target);
            if (auto* app = juce::JUCEApplicationBase::getInstance())
                app->systemRequestedQuit();
        });
    });
}

} // namespace alignpro_plugin
