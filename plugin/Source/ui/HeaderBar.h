// Header: logo, "THIS TRACK: <name>" (click = rename), undo, Advanced toggle, settings, help.
// ViewTabs: the Waveforms / Phase / Matrix strip shown in Advanced.
#pragma once
#include "Theme.h"
#include <functional>

namespace alignpro_plugin {

class IconButton final : public juce::Button {
public:
    enum class Icon { Gear, Help, Undo, Sliders, ChevronLeft, ChevronRight };
    IconButton(Icon icon, juce::String label = {});
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;
private:
    Icon icon_;
    juce::String label_;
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
    IconButton undoButton { IconButton::Icon::Undo };
    IconButton advancedButton { IconButton::Icon::Sliders, "Advanced" };
    IconButton gearButton { IconButton::Icon::Gear };
    IconButton helpButton { IconButton::Icon::Help };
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
