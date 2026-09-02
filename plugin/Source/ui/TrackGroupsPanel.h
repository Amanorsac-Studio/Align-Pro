// TRACK GROUPS column: collapsible group cards with track rows (REFERENCE badge, delay,
// correlation, polarity glyph) and an UNGROUPED section listing every registered instance that
// belongs to no group. Click selects a track; double-click a name renames it inline; right-click
// offers reference / group / rename options; dragging a row onto a group card moves it.
// "+" in the header and "+ Add Group" at the bottom add a group.
#pragma once
#include "HeaderBar.h"
#include "Theme.h"
#include <functional>
#include <set>

namespace alignpro_plugin {

class TrackGroupsPanel final : public juce::Component, public juce::TooltipClient {
public:
    explicit TrackGroupsPanel(const UiState& state);
    void paint(juce::Graphics&) override;
    void resized() override;
    void refresh();   ///< call when the analysis / selection changed
    juce::String getTooltip() override;

    std::function<void(int trackId, int groupIdx)> onTrackSelected;
    std::function<void(int groupIdx, int trackId)> onSetReference;
    std::function<void(int trackId, int groupIdx)> onMoveTrack;
    std::function<void(int trackId)> onRemoveFromGroup;
    std::function<void(int trackId, bool inverted)> onPolarityToggled;
    std::function<void()> onAddGroup;
    std::function<void(int groupIdx)> onRemoveGroup;
    std::function<void(int groupIdx, juce::String name)> onRenameGroup;
    std::function<void(int trackId, juce::String name)> onRenameTrack;

private:
    class List final : public juce::Component,
                       public juce::TooltipClient,
                       private juce::TextEditor::Listener {
    public:
        explicit List(TrackGroupsPanel& owner);
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        int  preferredHeight() const;
        juce::String getTooltip() override;
    private:
        enum class Kind { GroupHeader, Track, Polarity, Badge, UngroupedHeader };
        struct Hit {
            Kind kind = Kind::Track;
            int groupIdx = -1;               ///< -1 for the ungrouped section
            int trackId = -1;
            juce::Rectangle<int> r;          ///< hit rectangle
            juce::Rectangle<int> nameRect;   ///< where the name is drawn (inline editor)
            juce::Rectangle<int> card;       ///< whole card (drop target)
        };
        std::vector<Hit> hits_;
        TrackGroupsPanel& owner_;
        int hoverTrack_ = -1;
        int dragTrack_ = -1;
        bool dragging_ = false;
        juce::Point<int> dragPos_;
        int dropGroup_ = -2;                 ///< -2 none, -1 ungrouped, >= 0 group card
        juce::TextEditor editor_;
        int editTrack_ = -1, editGroup_ = -1;

        void layoutHits();
        const Hit* hitAt(juce::Point<int> p, Kind kind) const;
        int groupCardAt(juce::Point<int> p) const;
        void showTrackMenu(const Hit& h);
        void showGroupMenu(const Hit& h);
        void beginEdit(const Hit& h);
        void endEdit(bool commit);
        void textEditorReturnKeyPressed(juce::TextEditor&) override { endEdit(true); }
        void textEditorEscapeKeyPressed(juce::TextEditor&) override { endEdit(false); }
        void textEditorFocusLost(juce::TextEditor&) override { endEdit(true); }
        void paintTrackRow(juce::Graphics& g, const Hit& h, bool ungrouped);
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
