#include "PluginEditor.h"
#include "ui/DemoAnalysis.h"

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr int kMargin   = 16;
constexpr int kGap      = 12;
constexpr int kLeftW    = 330;
constexpr int kRightW   = 292;
constexpr int kRow1H    = 64;
constexpr int kRow2Y    = 76;
constexpr int kRow2H    = 76;
constexpr int kColumnsY = 164;
constexpr int kBottomY  = 916;
constexpr int kBottomH  = 84;
constexpr int kViewTabsH = 36;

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
      statusBar_(param(p.apvts(), ParamIDs::bypass)),
      control_(param(p.apvts(), ParamIDs::amount)),
      listen_(param(p.apvts(), ParamIDs::listenBefore)),
      licenseGate_(p.licenseClient())
{
    setLookAndFeel(&lookAndFeel_);
    state_.thisInstanceId = processor_.instanceId();

    addAndMakeVisible(content_);
    addChildComponent(licenseGate_);   // covers the whole editor; shown/hidden in updateStatus()
    content_.setSize(kDesignWidth, kDesignHeight);
    for (auto* c : std::initializer_list<juce::Component*> { &header_, &modeTabs_, &globalCorrelation_, &trackGroups_, &alignAll_,
                                                            &viewTabs_, &waveform_, &phase_, &matrix_, &correlation_, &statusBar_,
                                                            &control_, &delayOverride_, &reference_, &polarity_, &listen_ })
        content_.addAndMakeVisible(c);
    content_.addChildComponent(toast_);   // on top of everything, shown transiently
    showCentreView(kWaveforms);
    setWantsKeyboardFocus(true);          // Ctrl+Z

    // ---- wiring ------------------------------------------------------------------------------
    alignAll_.setTooltip("Capture every registered instance, group the mics and align each group to its reference");
    alignAll_.onClick = [this]
    {
        processor_.alignAll();
        updateStatus();
    };
    header_.undoButton.onClick = [this] { undo(); };
    delayOverride_.onDelayReset = [this] { toast("Delay reset to zero"); };
    listen_.onListenChanged = [this](bool before) { toast(before ? "Listening: Before" : "Listening: After"); };
    statusBar_.onBypassChanged = [this](bool bypassed) { toast(bypassed ? "Processing bypassed" : "Processing active"); };
    modeTabs_.onModeChanged = [this](bool manual)
    {
        state_.manualMode = manual;
        control_.modeToggle.setRightSelected(manual);
    };
    control_.modeToggle.onChange = [this](bool manual)
    {
        state_.manualMode = manual;
        modeTabs_.setManual(manual);
    };
    viewTabs_.onChange = [this](int idx) { showCentreView(idx); };
    trackGroups_.onTrackSelected = [this](int trackId, int groupIdx)
    {
        const bool changed = trackId != state_.selectedTrackId && trackId >= 0;
        selectTrack(trackId, groupIdx);
        if (changed)
            toast("Selected " + state_.trackName(trackId));
    };
    auto setReference = [this](int groupIdx, int trackId)
    {
        SessionBus::get().setReference(groupIdx, trackId);
        toast("Reference: " + state_.trackName(trackId));
    };
    auto setPolarity = [this](int trackId, bool inv)
    {
        SessionBus::get().setPolarityOverride(trackId, inv);
        toast(inv ? "Polarity inverted" : "Polarity restored");
    };
    trackGroups_.onSetReference = setReference;
    trackGroups_.onMoveTrack = [this](int trackId, int groupIdx)
    {
        auto& bus = SessionBus::get();
        if (groupIdx < 0)
            groupIdx = bus.addGroup();   // "New group"
        bus.moveTrackToGroup(trackId, groupIdx);
        toast(state_.trackName(trackId) + " moved to group " + juce::String(groupIdx + 1));
    };
    trackGroups_.onRemoveFromGroup = [this](int trackId)
    {
        SessionBus::get().removeTrackFromGroups(trackId);
        toast(state_.trackName(trackId) + " removed from its group");
    };
    trackGroups_.onPolarityToggled = setPolarity;
    trackGroups_.onAddGroup = [this] { SessionBus::get().addGroup(); toast("Group added"); };
    trackGroups_.onRemoveGroup = [this](int groupIdx)
    {
        SessionBus::get().removeGroup(groupIdx);
        toast("Group " + juce::String(groupIdx + 1) + " removed");
    };
    trackGroups_.onRenameGroup = [this](int groupIdx, juce::String name)
    {
        SessionBus::get().renameGroup(groupIdx, name.toStdString());
        toast("Group renamed: " + name);
    };
    trackGroups_.onRenameTrack = [this](int trackId, juce::String name) { renameTrack(trackId, name); toast("Renamed: " + name.trim()); };
    matrix_.onPairSelected = [this](int trackA, int)
    {
        const auto* t = state_.track(trackA);
        selectTrack(trackA, t != nullptr ? t->groupIndex : -1);
    };
    delayOverride_.onDelayChanged = [](int trackId, double ms) { SessionBus::get().setDelayOverride(trackId, ms); };
    reference_.onReferenceChosen = setReference;
    polarity_.onToggled = setPolarity;

    licenseGate_.onClose = [this]
    {
        manualGateOpen_ = false;
        content_.setVisible(true);
        licenseGate_.setVisible(false);
    };
    header_.thisTrack.onClick = [this] { promptRenameThisTrack(); };
    header_.gearButton.onClick = [this] { showSettingsMenu(); };
    header_.presetsButton.onClick = [this] { showPresetsMenu(); };
    header_.saveButton.onClick = [this] { promptSavePreset(); };
    header_.resetButton.onClick = [this] { processor_.resetToDefaults(); refreshPresetBox(); toast("Parameters reset to defaults"); };
    header_.helpButton.onClick = [this] { showHelp(); };
    header_.prevButton.onClick = [this]
    {
        const int n = header_.presetBox.getNumItems();
        if (n > 0) header_.presetBox.setSelectedItemIndex((header_.presetBox.getSelectedItemIndex() + n - 1) % n);
    };
    header_.nextButton.onClick = [this]
    {
        const int n = header_.presetBox.getNumItems();
        if (n > 0) header_.presetBox.setSelectedItemIndex((header_.presetBox.getSelectedItemIndex() + 1) % n);
    };
    header_.presetBox.onChange = [this]
    {
        // ids 1..N = factory presets, then the user presets on disk
        const int id = header_.presetBox.getSelectedId();
        const int numFactory = (int) AlignProProcessor::factoryPresets().size();
        if (id <= 0)
            return;
        if (id <= numFactory) processor_.loadFactoryPreset(id - 1);
        else processor_.loadPreset(header_.presetBox.getText());
        toast("Preset: " + header_.presetBox.getText());
    };
    refreshPresetBox();

    // ---- size / aspect ratio -------------------------------------------------------------------
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio((double) kDesignWidth / (double) kDesignHeight);
    setResizeLimits(768, 512, 3072, 2048);
    setSize(kDesignWidth, kDesignHeight);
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
              getLocalBounds().removeFromBottom(18), juce::Justification::centred);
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
        "1. Insert AlignPro on every mic of the source (kick in, kick out, sub kick, snare top / bottom...).\n"
        "2. Play about 10 seconds of the part.\n"
        "3. Press ALIGN ALL in any instance: the mics are grouped by correlation and each group is aligned "
        "to its reference (earliest arrival).\n"
        "4. Check the groups and the reference of each group in TRACK GROUPS.\n"
        "5. Adjust Amount by ear, ideally in mono.\n"
        "6. LISTEN Before / After to compare.\n\n"
        "Double-click a track name to rename it. Right-click a track for reference / group actions. "
        "Click the delay box to reset an override, double-click it to type a value. Ctrl+Z undoes the last change.\n\n"
        "What AlignPro does NOT do: it never quantises or edits timing - only a constant delay, "
        "polarity and phase correction per mic.");
}

void AlignProEditor::layoutContent()
{
    header_.setBounds(0, 0, kDesignWidth, kRow1H);

    const int leftX = kMargin;
    const int centreX = leftX + kLeftW + kGap;
    const int rightX = kDesignWidth - kMargin - kRightW;
    const int centreW = rightX - kGap - centreX;

    modeTabs_.setBounds(leftX, kRow2Y, 640, kRow2H);
    globalCorrelation_.setBounds(rightX - 420, kRow2Y, 420 + kRightW, kRow2H);

    const int columnsBottom = kBottomY - kGap;
    trackGroups_.setBounds(leftX, kColumnsY, kLeftW, columnsBottom - kColumnsY);
    alignAll_.setBounds(leftX, kBottomY, kLeftW, kBottomH);

    const int correlationH = 102;
    int y = kColumnsY;
    viewTabs_.setBounds(centreX, y, centreW, kViewTabsH);
    y += kViewTabsH + kGap;
    const int viewH = columnsBottom - correlationH - kGap - y;
    for (auto* v : std::initializer_list<juce::Component*> { &waveform_, &phase_, &matrix_ })
        v->setBounds(centreX, y, centreW, viewH);
    y += viewH + kGap;
    correlation_.setBounds(centreX, y, centreW, columnsBottom - y);
    statusBar_.setBounds(centreX, kBottomY, centreW, kBottomH);

    y = kColumnsY;
    control_.setBounds(rightX, y, kRightW, 322);
    y += 322 + kGap;
    delayOverride_.setBounds(rightX, y, kRightW, 168);
    y += 168 + kGap;
    reference_.setBounds(rightX, y, kRightW, 124);
    y += 124 + kGap;
    polarity_.setBounds(rightX, y, kRightW, columnsBottom - y);
    listen_.setBounds(rightX, kBottomY, kRightW, kBottomH);
    // toast: bottom centre, floating just above the bottom row over the centre column
    toast_.setBounds(centreX, kBottomY - 44 - 6, centreW, 44);
}

void AlignProEditor::showCentreView(int idx)
{
    waveform_.setVisible(idx == kWaveforms);
    phase_.setVisible(idx == kPhase);
    matrix_.setVisible(idx == kMatrix);
    if (viewTabs_.selected() != idx)
        viewTabs_.setSelected(idx, juce::dontSendNotification);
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
    ++ticks_;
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
    if (licensed && ! wasLicensed_)
        toast("Activated.");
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
    pullInstances();

    // keep the selection valid; default to the first non-reference track of the first group
    if (state_.track(state_.selectedTrackId) == nullptr || state_.group(state_.selectedGroupIdx) == nullptr)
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
    else if (const auto* t = state_.track(state_.selectedTrackId); t != nullptr && t->groupIndex >= 0)
        state_.selectedGroupIdx = t->groupIndex;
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
    delayOverride_.refresh();
    reference_.refresh();
    polarity_.refresh();
    updateStatus();
    content_.repaint();
}

void AlignProEditor::updateStatus()
{
    auto& bus = SessionBus::get();
    const bool analysing = bus.isAnalysing();
    alignAll_.setEnabled(! analysing);
    alignAll_.setButtonText(analysing ? "ANALYSING..." : "ALIGN ALL");
    statusBar_.setAnalysing(analysing);
    header_.undoButton.setEnabled(bus.canUndo());
    header_.undoButton.setTooltip(bus.canUndo() ? "Undo last change (Ctrl+Z): " + bus.undoLabel()
                                                : juce::String("Undo last change (Ctrl+Z)"));
    if (wasAnalysing_ && ! analysing)
    {
        const int groups = (int) state_.analysis.groups.size();
        toast(state_.hasAnalysis() ? "Alignment complete: " + juce::String(groups) + (groups == 1 ? " group" : " groups")
                                   : juce::String("Analysis finished: no captures"));
    }
    wasAnalysing_ = analysing;
    auto status = bus.statusText();
    if (analysing)
    {
        const juce::String dots = juce::String::repeatedString(".", 1 + ticks_ % 3);
        statusBar_.setStatus("Analysing" + dots, status.isNotEmpty() ? status : "Grouping, time alignment, phase match", false);
    }
    else if (state_.hasAnalysis())
    {
        auto parts = juce::StringArray::fromTokens(status, "/", {});
        statusBar_.setStatus(parts.size() > 0 ? parts[0].trim() : "Alignment complete",
                             parts.size() > 1 ? parts[1].trim() : juce::String(state_.analysis.groups.size()) + " group(s)", true);
    }
    else
    {
        const int n = (int) state_.instances.size();
        auto parts = juce::StringArray::fromTokens(status, "/", {});
        statusBar_.setStatus(parts.size() > 1 ? parts[0].trim()
                                              : n <= 1 ? juce::String("Ready - 1 instance registered")
                                                       : "Ready - " + juce::String(n) + " instances registered",
                             parts.size() > 1 ? parts[1].trim() : juce::String(kNotAnalysedHint), false);
    }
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
        processor_.setUserTrackName(name);
    else
        SessionBus::get().setInstanceName(trackId, name.trim().toStdString(), true);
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

void AlignProEditor::refreshPresetBox()
{
    auto& box = header_.presetBox;
    box.clear(juce::dontSendNotification);
    int id = 1;
    int select = 1;
    for (const auto& fp : AlignProProcessor::factoryPresets())
    {
        box.addItem(fp.name, id);
        if (processor_.currentPresetName() == fp.name)
            select = id;
        ++id;
    }
    const auto users = processor_.presetNames();
    if (! users.isEmpty())
        box.addSeparator();
    for (const auto& n : users)
    {
        box.addItem(n, id);
        if (n == processor_.currentPresetName())
            select = id;
        ++id;
    }
    box.setSelectedId(select, juce::dontSendNotification);
}

void AlignProEditor::showSettingsMenu()
{
    auto& apvts = processor_.apvts();
    juce::PopupMenu m;
    m.addSectionHeader("Session");
    m.addItem(1, "Load demo analysis");
    m.addItem(2, "Clear analysis (keep groups)", state_.hasAnalysis());
    m.addItem(5, "Reset session (clear analysis and all groups)", state_.hasAnalysis() || ! state_.analysis.groups.empty());
    m.addSeparator();
    m.addItem(6, "Manage license...");
    m.addSeparator();
    juce::PopupMenu look;
    const float lookNow = param(apvts, ParamIDs::lookaheadMs).convertFrom0to1(param(apvts, ParamIDs::lookaheadMs).getValue());
    for (int ms : { 5, 10, 20, 50, 100 })
        look.addItem(100 + ms, juce::String(ms) + " ms", true, (int) std::lround(lookNow) == ms);
    m.addSubMenu("Max delay / latency", look);
    juce::PopupMenu sens;
    const float sensNow = param(apvts, ParamIDs::groupSensitivity).convertFrom0to1(param(apvts, ParamIDs::groupSensitivity).getValue());
    for (int s : { 30, 45, 60, 75 })
        sens.addItem(200 + s, juce::String(s) + " %", true, std::abs(sensNow * 100.0f - (float) s) < 5.0f);
    m.addSubMenu("Group sensitivity", sens);
    const bool spectral = param(apvts, ParamIDs::spectralEnabled).getValue() > 0.5f;
    m.addItem(3, "Spectral phase correction", true, spectral);
    m.addSeparator();
    m.addItem(4, "Open presets folder");

    juce::Component::SafePointer<AlignProEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&header_.gearButton), [safe](int r)
    {
        if (safe == nullptr || r == 0)
            return;
        auto& apvts = safe->processor_.apvts();
        if (r == 1) safe->loadDemoAnalysis();
        else if (r == 2) SessionBus::get().clearAnalysis();
        else if (r == 5) SessionBus::get().resetSession();
        else if (r == 6) safe->showLicenseGateManually();
        else if (r == 3)
        {
            auto& p = param(apvts, ParamIDs::spectralEnabled);
            p.setValueNotifyingHost(p.getValue() > 0.5f ? 0.0f : 1.0f);
        }
        else if (r == 4)
        {
            AlignProProcessor::presetDirectory().createDirectory();
            AlignProProcessor::presetDirectory().revealToUser();
        }
        else if (r >= 100 && r < 200)
        {
            auto& p = param(apvts, ParamIDs::lookaheadMs);
            p.setValueNotifyingHost(p.convertTo0to1((float) (r - 100)));
        }
        else if (r >= 200 && r < 300)
        {
            auto& p = param(apvts, ParamIDs::groupSensitivity);
            p.setValueNotifyingHost(p.convertTo0to1((float) (r - 200) / 100.0f));
        }
    });
}

void AlignProEditor::showPresetsMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("Factory presets");
    const auto& factory = AlignProProcessor::factoryPresets();
    for (size_t i = 0; i < factory.size(); ++i)
        m.addItem(1000 + (int) i, factory[i].name, true, processor_.currentPresetName() == factory[i].name);
    auto names = processor_.presetNames();
    if (! names.isEmpty())
        m.addSectionHeader("User presets");
    int id = 10;
    for (const auto& n : names)
        m.addItem(id++, n, true, n == processor_.currentPresetName());
    m.addSeparator();
    m.addItem(2, "Save preset...");
    m.addItem(3, "Open presets folder");
    juce::Component::SafePointer<AlignProEditor> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&header_.presetsButton), [safe, names](int r)
    {
        if (safe == nullptr || r == 0)
            return;
        if (r >= 1000) { safe->processor_.loadFactoryPreset(r - 1000); safe->refreshPresetBox(); }
        else if (r == 2) safe->promptSavePreset();
        else if (r == 3)
        {
            AlignProProcessor::presetDirectory().createDirectory();
            AlignProProcessor::presetDirectory().revealToUser();
        }
        else if (r >= 10 && r - 10 < names.size())
        {
            safe->processor_.loadPreset(names[r - 10]);
            safe->refreshPresetBox();
        }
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
            safe->processor_.savePreset(w->getTextEditorContents("name").trim());
            safe->refreshPresetBox();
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
        safe->loadDemoAnalysis();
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
