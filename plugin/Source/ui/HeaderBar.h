// Header row 1: logo, preset navigator (< combo A/B  A>B  reset), Save / Presets / gear / help.
// Header row 2 (ModeTabs): AUTO / MANUAL tabs.
#pragma once
#include "Theme.h"
#include <functional>

namespace alignpro_plugin {

class IconButton final : public juce::Button {
public:
    enum class Icon { Save, Folder, Gear, Help, Reset, Target, Sliders, ChevronLeft, ChevronRight, Plus };
    IconButton(Icon icon, juce::String label = {});
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
    void setAccent(bool a) { accent_ = a; repaint(); }
private:
    Icon icon_;
    juce::String label_;
    bool accent_ = false;
};

class HeaderBar final : public juce::Component {
public:
    HeaderBar();
    void paint(juce::Graphics&) override;
    void resized() override;

    juce::ComboBox presetBox;
    IconButton prevButton { IconButton::Icon::ChevronLeft };
    IconButton nextButton { IconButton::Icon::ChevronRight };
    juce::TextButton abButton { "A / B" };
    juce::TextButton copyButton { "A > B" };
    IconButton resetButton { IconButton::Icon::Reset };
    IconButton saveButton { IconButton::Icon::Save, "Save" };
    IconButton presetsButton { IconButton::Icon::Folder, "Presets" };
    IconButton gearButton { IconButton::Icon::Gear };
    IconButton helpButton { IconButton::Icon::Help };

    void setSlotLabel(const juce::String& s) { slotLabel_ = s; repaint(); }
private:
    juce::String slotLabel_ { "A" };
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

} // namespace alignpro_plugin
