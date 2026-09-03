// Header row 1: logo, "THIS TRACK: <name>" (click / pencil = rename), preset navigator
// (< combo > reset), Save / Presets / gear / help. Header row 2 (ModeTabs): AUTO / MANUAL tabs.
#pragma once
#include "Theme.h"
#include <functional>

namespace alignpro_plugin {

class IconButton final : public juce::Button {
public:
    enum class Icon { Save, Folder, Gear, Help, Reset, Undo, Target, Sliders, ChevronLeft, ChevronRight, Plus };
    IconButton(Icon icon, juce::String label = {});
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    void setAccent(bool a) { accent_ = a; repaint(); }
private:
    Icon icon_;
    juce::String label_;
    bool accent_ = false;
};

/// "THIS TRACK: Kick In" + pencil icon. Clicking it renames the instance's own track. While the
/// name is still the default "Track N" a "click to name this track" placeholder is shown.
class ThisTrackLabel final : public juce::Button {
public:
    ThisTrackLabel() : juce::Button("This track") {}
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    /// `source`: "default" | "host" | "ara" | "user" (drives the placeholder and the tooltip).
    void setTrackName(const juce::String& name, bool userNamed, const juce::String& source = "default");
private:
    juce::String name_ { "Track" };
    juce::String source_ { "default" };
    bool userNamed_ = false;
};

class HeaderBar final : public juce::Component {
public:
    HeaderBar();
    void paint(juce::Graphics&) override;
    void resized() override;

    ThisTrackLabel thisTrack;
    juce::ComboBox presetBox;
    IconButton prevButton { IconButton::Icon::ChevronLeft };
    IconButton nextButton { IconButton::Icon::ChevronRight };
    IconButton resetButton { IconButton::Icon::Reset };
    IconButton undoButton { IconButton::Icon::Undo };
    IconButton saveButton { IconButton::Icon::Save, "Save" };
    IconButton presetsButton { IconButton::Icon::Folder, "Presets" };
    IconButton gearButton { IconButton::Icon::Gear };
    IconButton helpButton { IconButton::Icon::Help };
};

class ModeTabs final : public juce::Component {
public:
    ModeTabs();
    void resized() override;
    void paint(juce::Graphics&) override;
    void setManual(bool manual);
    bool isManual() const { return manual_; }
    std::function<void(bool manual)> onModeChanged;
private:
    class Tab final : public juce::Button {
    public:
        Tab(juce::String title, juce::String subtitle, bool target)
            : juce::Button(title), title_(std::move(title)), subtitle_(std::move(subtitle)), target_(target) {}
        void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    private:
        juce::String title_, subtitle_;
        bool target_;
    };
    Tab autoTab { "AUTO", "One-click alignment", true };
    Tab manualTab { "MANUAL", "Fine-tune controls", false };
    bool manual_ = false;
};

/// Small tab strip ("WAVEFORMS | PHASE | MATRIX") above the centre column.
class ViewTabs final : public juce::Component {
public:
    explicit ViewTabs(juce::StringArray titles);
    void resized() override;
    void paint(juce::Graphics&) override;
    void setSelected(int idx, juce::NotificationType notify = juce::sendNotification);
    int  selected() const { return selected_; }
    std::function<void(int idx)> onChange;
private:
    class Tab final : public juce::Button {
    public:
        explicit Tab(const juce::String& t) : juce::Button(t) {}
        void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    };
    juce::OwnedArray<Tab> tabs_;
    int selected_ = 0;
};

} // namespace alignpro_plugin
