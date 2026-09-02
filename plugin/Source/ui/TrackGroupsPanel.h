// TRACK GROUPS column: collapsible group cards with track rows (REF badge, delay, correlation,
// polarity glyph). Click selects a track; right-click offers "Set as reference" and
// "Move to group ...". "+" in the header and "+ Add Group" at the bottom add a group.
#pragma once
#include "HeaderBar.h"
#include "Theme.h"
#include <functional>
#include <set>

namespace alignpro_plugin {

class TrackGroupsPanel final : public juce::Component {
public:
    explicit TrackGroupsPanel(const UiState& state);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();   ///< call when the analysis / selection changed

    std::function<void(int trackId, int groupIdx)> onTrackSelected;
    std::function<void(int groupIdx, int trackId)> onSetReference;
    std::function<void(int trackId, int groupIdx)> onMoveTrack;
    std::function<void(int trackId, bool inverted)> onPolarityToggled;
    std::function<void()> onAddGroup;

private:
    class List final : public juce::Component {
    public:
        explicit List(TrackGroupsPanel& owner) : owner_(owner) {}
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        int  preferredHeight() const;
    private:
        struct Hit { int groupIdx = -1; int trackId = -1; bool header = false; bool polarity = false; juce::Rectangle<int> r; };
        std::vector<Hit> hits_;
        TrackGroupsPanel& owner_;
        int hoverTrack_ = -1;
        void layoutHits();
        void showTrackMenu(const Hit& h);
    };

    const UiState& state_;
    std::set<int> collapsed_;
    juce::Viewport viewport_;
    List list_ { *this };
    IconButton addButton { IconButton::Icon::Plus };
    juce::TextButton addGroupButton { "+  Add Group" };
    friend class List;
};

} // namespace alignpro_plugin
