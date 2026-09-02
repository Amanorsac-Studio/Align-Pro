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
    const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), getButtonText());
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
      listen_(param(p.apvts(), ParamIDs::listenBefore))
{
    setLookAndFeel(&lookAndFeel_);
    state_.thisInstanceId = processor_.instanceId();

    addAndMakeVisible(content_);
    content_.setSize(kDesignWidth, kDesignHeight);
    for (auto* c : std::initializer_list<juce::Component*> { &header_, &modeTabs_, &globalCorrelation_, &trackGroups_, &alignAll_,
                                                            &waveform_, &phase_, &correlation_, &statusBar_, &control_, &delayOverride_,
                                                            &reference_, &polarity_, &listen_ })
        content_.addAndMakeVisible(c);

    // ---- wiring ------------------------------------------------------------------------------
    alignAll_.onClick = [this]
    {
        processor_.alignAll();
        updateStatus();
    };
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
    trackGroups_.onTrackSelected = [this](int trackId, int groupIdx) { selectTrack(trackId, groupIdx); };
    trackGroups_.onSetReference = [](int groupIdx, int trackId) { SessionBus::get().setReference(groupIdx, trackId); };
    trackGroups_.onMoveTrack = [](int trackId, int groupIdx) { SessionBus::get().moveTrackToGroup(trackId, groupIdx); };
    trackGroups_.onPolarityToggled = [](int trackId, bool inv) { SessionBus::get().setPolarityOverride(trackId, inv); };
    trackGroups_.onAddGroup = [] { SessionBus::get().addGroup(); };
    delayOverride_.onDelayChanged = [](int trackId, double ms) { SessionBus::get().setDelayOverride(trackId, ms); };
    reference_.onReferenceChosen = [](int groupIdx, int trackId) { SessionBus::get().setReference(groupIdx, trackId); };
    polarity_.onToggled = [](int trackId, bool inv) { SessionBus::get().setPolarityOverride(trackId, inv); };

    header_.gearButton.onClick = [this] { showSettingsMenu(); };
    header_.presetsButton.onClick = [this] { showPresetsMenu(); };
    header_.saveButton.onClick = [this] { promptSavePreset(); };
    header_.resetButton.onClick = [this] { processor_.resetToDefaults(); refreshPresetBox(); };
    header_.abButton.onClick = [this]
    {
        processor_.selectSlot((processor_.currentSlot() + 1) % AlignProProcessor::kNumPresetSlots);
        header_.setSlotLabel(juce::String::charToString((juce::juce_wchar) ('A' + processor_.currentSlot())));
    };
    header_.copyButton.onClick = [this] { processor_.copySlotToNext(); };
    header_.helpButton.onClick = [this]
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "AlignPro",
            "Insert one AlignPro instance on every microphone track, play the section you want to align, "
            "then press ALIGN ALL from any instance. Every instance shows the whole session; select a track "
            "to inspect it, right-click a track to change its reference or group.");
    };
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
        const auto name = header_.presetBox.getText();
        if (name.isEmpty())
            return;
        if (name == "Default") processor_.resetToDefaults();
        else processor_.loadPreset(name);
    };
    header_.setSlotLabel(juce::String::charToString((juce::juce_wchar) ('A' + processor_.currentSlot())));
    refreshPresetBox();

    // ---- size / aspect ratio -------------------------------------------------------------------
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio((double) kDesignWidth / (double) kDesignHeight);
    setResizeLimits(768, 512, 3072, 2048);
    setSize(kDesignWidth, kDesignHeight);
    layoutContent();

    SessionBus::get().addListener(this);
    pullAnalysis();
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
    SessionBus::get().removeListener(this);
    setLookAndFeel(nullptr);
}

void AlignProEditor::paint(juce::Graphics& g)
{
    g.fillAll(background);
}

void AlignProEditor::resized()
{
    const float scale = (float) getWidth() / (float) kDesignWidth;
    content_.setTransform(juce::AffineTransform::scale(scale));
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

    const int waveH = 396, phaseH = 218;
    int y = kColumnsY;
    waveform_.setBounds(centreX, y, centreW, waveH);
    y += waveH + kGap;
    phase_.setBounds(centreX, y, centreW, phaseH);
    y += phaseH + kGap;
    correlation_.setBounds(centreX, y, centreW, columnsBottom - y);
    statusBar_.setBounds(centreX, kBottomY, centreW, kBottomH);

    y = kColumnsY;
    control_.setBounds(rightX, y, kRightW, 336);
    y += 336 + kGap;
    delayOverride_.setBounds(rightX, y, kRightW, 168);
    y += 168 + kGap;
    reference_.setBounds(rightX, y, kRightW, 92);
    y += 92 + kGap;
    polarity_.setBounds(rightX, y, kRightW, columnsBottom - y);
    listen_.setBounds(rightX, kBottomY, kRightW, kBottomH);
}

// ---- session -------------------------------------------------------------------------------------

void AlignProEditor::sessionAnalysisChanged() { pullAnalysis(); }
void AlignProEditor::sessionSettingsChanged() { updateStatus(); }

void AlignProEditor::timerCallback()
{
    if (SessionBus::get().version() != lastVersion_)
        pullAnalysis();
    updateStatus();
}

void AlignProEditor::pullAnalysis()
{
    auto& bus = SessionBus::get();
    lastVersion_ = bus.version();
    state_.analysis = bus.getAnalysis();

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
    auto status = bus.statusText();
    if (analysing)
        statusBar_.setStatus("Analysing...", status, false);
    else if (state_.hasAnalysis())
    {
        auto parts = juce::StringArray::fromTokens(status, "/", {});
        statusBar_.setStatus(parts.size() > 0 ? parts[0].trim() : "Alignment complete",
                             parts.size() > 1 ? parts[1].trim() : juce::String(state_.analysis.groups.size()) + " group(s)", true);
    }
    else
        statusBar_.setStatus("Ready", status.isNotEmpty() ? status : "Press ALIGN ALL to analyse the session", false);
}

void AlignProEditor::loadDemoAnalysis()
{
    SessionBus::get().setAnalysis(makeDemoAnalysis(processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : 48000.0));
    pullAnalysis();
}

// ---- menus / presets -----------------------------------------------------------------------------

void AlignProEditor::refreshPresetBox()
{
    auto& box = header_.presetBox;
    box.clear(juce::dontSendNotification);
    box.addItem("Default", 1);
    int id = 2;
    int select = 1;
    for (const auto& n : processor_.presetNames())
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
    m.addItem(2, "Clear analysis", state_.hasAnalysis());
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
    m.addSectionHeader("Presets");
    m.addItem(1, "Default");
    auto names = processor_.presetNames();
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
        if (r == 1) { safe->processor_.resetToDefaults(); safe->refreshPresetBox(); }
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
    w->addTextEditor("name", processor_.currentPresetName() == "Default" ? juce::String("My Preset") : processor_.currentPresetName());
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
        safe->loadDemoAnalysis();
        juce::Timer::callAfterDelay(400, [safe, target]
        {
            if (safe != nullptr)
                safe->saveSnapshot(target);
            if (auto* app = juce::JUCEApplicationBase::getInstance())
                app->systemRequestedQuit();
        });
    });
}

} // namespace alignpro_plugin
