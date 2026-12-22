#include "TrackGroupsPanel.h"
#include <cmath>

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr int kTitleH   = 38;
constexpr int kCaptionH = 22;
constexpr int kHeaderH  = 52;
constexpr int kSectionH = 34;
constexpr int kRowH     = 40;
constexpr int kCardGap  = 10;
constexpr int kCardPad  = 8;

const char* const kPanelInfo =
    "TRACK GROUPS\nA group is a set of mics that hear the same source. AlignPro finds the groups by listening. "
    "In each group one mic is the reference and the others are moved to line up with it.\n"
    "Click a track to see it. Double-click a name to rename it. Right-click for more, or drag a track to another group.";
const char* const kReferenceTip =
    "The other mics in this group line up with this one. AlignPro picks the mic the sound reaches first; "
    "right-click another track to use that one instead.";
} // namespace

TrackGroupsPanel::TrackGroupsPanel(const UiState& state) : state_(state)
{
    addAndMakeVisible(viewport_);
    viewport_.setViewedComponent(&list_, false);
    viewport_.setScrollBarsShown(true, false, true, false);
    viewport_.setScrollBarThickness(6);
    addChildComponent(addGroupButton);
    addGroupButton.getProperties().set("style", "outline");
    addGroupButton.onClick = [this] { if (onAddGroup) onAddGroup(); };
    addGroupButton.setTooltip("Add an empty group (then drag tracks onto it or use \"Move to group\")");
}

juce::String TrackGroupsPanel::getTooltip()
{
    return getMouseXYRelative().getY() < kTitleH + kCaptionH ? juce::String(kPanelInfo) : juce::String();
}

void TrackGroupsPanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    drawPanelTitle(g, getLocalBounds(), "Track Groups");
    auto caption = getLocalBounds().withTrimmedTop(kTitleH - 6).removeFromTop(kCaptionH).reduced(16, 0);
    g.setColour(textDim);
    g.setFont(font(12.0f));
    g.drawText("Mics that hear the same source", caption, juce::Justification::topLeft);
}

void TrackGroupsPanel::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop(kTitleH + kCaptionH - 4);
    addGroupButton.setVisible(state_.advanced);
    if (state_.advanced)
        addGroupButton.setBounds(r.removeFromBottom(56).reduced(12, 10));
    else
        r.removeFromBottom(10);
    viewport_.setBounds(r.reduced(12, 0));
    list_.setSize(viewport_.getMaximumVisibleWidth(), juce::jmax(viewport_.getHeight(), list_.preferredHeight()));
}

void TrackGroupsPanel::refresh()
{
    if (addGroupButton.isVisible() != state_.advanced)
        resized();
    list_.setSize(viewport_.getMaximumVisibleWidth(), juce::jmax(viewport_.getHeight(), list_.preferredHeight()));
    list_.repaint();
    repaint();
}

// ---- List ------------------------------------------------------------------------------------------

TrackGroupsPanel::List::List(TrackGroupsPanel& owner) : owner_(owner)
{
    addChildComponent(editor_);
    editor_.setFont(font(14.0f, true));
    editor_.setSelectAllWhenFocused(true);
    editor_.setIndents(6, 2);
    editor_.addListener(this);
}

int TrackGroupsPanel::List::preferredHeight() const
{
    int h = 0;
    for (size_t gi = 0; gi < owner_.state_.analysis.groups.size(); ++gi)
    {
        h += kHeaderH;
        if (owner_.collapsed_.count((int) gi) == 0)
            h += juce::jmax(1, (int) owner_.state_.analysis.groups[gi].trackIds.size()) * kRowH + kCardPad;
        h += kCardGap;
    }
    const auto ungrouped = owner_.state_.ungroupedIds();
    if (! ungrouped.empty())
        h += kSectionH + (int) ungrouped.size() * kRowH + kCardPad + kCardGap;
    return h;
}

void TrackGroupsPanel::List::layoutHits()
{
    hits_.clear();
    int y = 0;
    const int w = getWidth();
    auto& a = owner_.state_.analysis;
    auto addTrackRow = [&](int gi, int id, int ry, juce::Rectangle<int> card)
    {
        Hit row;
        row.kind = Kind::Track;
        row.groupIdx = gi;
        row.trackId = id;
        row.r = { 0, ry, w, kRowH };
        row.card = card;
        row.nameRect = { 10, ry + 6, w - 10 - 150, kRowH - 12 };
        hits_.push_back(row);
        Hit pol = row;
        pol.kind = Kind::Polarity;
        pol.r = juce::Rectangle<int>(w - 40, ry, 36, kRowH);
        hits_.push_back(pol);
    };
    for (size_t gi = 0; gi < a.groups.size(); ++gi)
    {
        const bool collapsed = owner_.collapsed_.count((int) gi) > 0;
        const int rows = collapsed ? 0 : juce::jmax(1, (int) a.groups[gi].trackIds.size());
        const int cardH = kHeaderH + (collapsed ? 0 : rows * kRowH + kCardPad);
        const juce::Rectangle<int> card(0, y, w, cardH);
        Hit header;
        header.kind = Kind::GroupHeader;
        header.groupIdx = (int) gi;
        header.r = { 0, y, w, kHeaderH };
        header.card = card;
        header.nameRect = { 36, y + 6, w - 36 - 40, 22 };
        hits_.push_back(header);
        y += kHeaderH;
        if (! collapsed)
        {
            for (int id : a.groups[gi].trackIds)
            {
                addTrackRow((int) gi, id, y, card);
                if (const auto* t = owner_.state_.track(id); t != nullptr && t->isReference)
                {
                    Hit badge;
                    badge.kind = Kind::Badge;
                    badge.groupIdx = (int) gi;
                    badge.trackId = id;
                    badge.r = juce::Rectangle<int>(w - 14 - 28 - 80, y + 8, 80, kRowH - 16);
                    badge.card = card;
                    hits_.push_back(badge);
                }
                y += kRowH;
            }
            y += kCardPad;
        }
        y += kCardGap;
    }
    const auto ungrouped = owner_.state_.ungroupedIds();
    if (! ungrouped.empty())
    {
        const juce::Rectangle<int> card(0, y, w, kSectionH + (int) ungrouped.size() * kRowH + kCardPad);
        Hit header;
        header.kind = Kind::UngroupedHeader;
        header.groupIdx = -1;
        header.r = { 0, y, w, kSectionH };
        header.card = card;
        hits_.push_back(header);
        y += kSectionH;
        for (int id : ungrouped)
        {
            addTrackRow(-1, id, y, card);
            y += kRowH;
        }
    }
}

const TrackGroupsPanel::List::Hit* TrackGroupsPanel::List::hitAt(juce::Point<int> p, Kind kind) const
{
    for (auto& h : hits_)
        if (h.kind == kind && h.r.contains(p))
            return &h;
    return nullptr;
}

int TrackGroupsPanel::List::groupCardAt(juce::Point<int> p) const
{
    for (auto& h : hits_)
        if ((h.kind == Kind::GroupHeader || h.kind == Kind::UngroupedHeader) && h.card.contains(p))
            return h.groupIdx;
    return -2;
}

void TrackGroupsPanel::List::paintTrackRow(juce::Graphics& g, const Hit& h, bool ungrouped)
{
    auto& st = owner_.state_;
    const int id = h.trackId;
    auto row = h.r;
    const auto* t = st.track(id);
    const bool selected = st.selectedTrackId == id;
    const bool hovered = hoverTrack_ == id;
    const bool beingDragged = dragging_ && dragTrack_ == id;
    if (selected || hovered)
    {
        g.setColour(selected ? accentDeep.withAlpha(0.22f) : textPrimary.withAlpha(0.04f));
        g.fillRoundedRectangle(row.reduced(6, 2).toFloat(), 5.0f);
        if (selected)
        {
            g.setColour(accent.withAlpha(0.6f));
            g.drawRoundedRectangle(row.reduced(6, 2).toFloat().reduced(0.5f), 5.0f, 1.0f);
        }
    }
    auto inner = row.reduced(14, 0);
    const bool isRef = ! ungrouped && t != nullptr && t->isReference;
    const bool inverted = t != nullptr && t->alignment.polarityInverted;
    const float alpha = beingDragged ? 0.4f : 1.0f;
    auto polArea = inner.removeFromRight(20).withSizeKeepingCentre(16, 16).toFloat();
    if (st.advanced || inverted)
        drawPolarityGlyph(g, polArea, (inverted ? accent : textFaint).withMultipliedAlpha(alpha), inverted ? 2.0f : 1.4f);
    inner.removeFromRight(8);

    if (ungrouped)
    {
        const bool shifted = t != nullptr && std::abs(t->alignment.delayMs) > 0.0005;
        g.setFont(font(12.0f));
        g.setColour(textFaint.brighter(0.2f).withMultipliedAlpha(alpha));
        g.drawText(t == nullptr ? (st.hasAnalysis() ? "new" : "") : st.isSilent(id) ? "no audio"
                                : shifted ? formatDelayMs(t->alignment.delayMs) : juce::String("left as is"),
                   inner.removeFromRight(76), juce::Justification::centredRight);
    }
    else if (isRef)
    {
        // the reference sits at 0 ms by definition: the badge takes the delay and match columns
        auto badge = inner.removeFromRight(80).withSizeKeepingCentre(80, 18).toFloat();
        g.setColour(accentDeep.withAlpha(0.28f).withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(badge, 9.0f);
        g.setColour(accent.brighter(0.4f).withMultipliedAlpha(alpha));
        g.setFont(font(9.5f, true).withExtraKerningFactor(0.08f));
        g.drawText("REFERENCE", badge.toNearestInt(), juce::Justification::centred);
    }
    else if (t != nullptr)
    {
        const float after = t->alignment.correlationAfter;
        auto match = inner.removeFromRight(36);
        if (st.isSilent(id))
        {
            g.setFont(font(12.0f));
            g.setColour(amber.withMultipliedAlpha(alpha));
            g.drawText("no audio", match.withLeft(match.getX() - 40), juce::Justification::centredRight);
        }
        else if (st.advanced)
        {
            g.setFont(font(13.0f, true));
            g.setColour(correlationColour(after).withMultipliedAlpha(alpha));
            g.drawText(juce::String(after, 2), match, juce::Justification::centredRight);
        }
        else
        {
            auto bar = match.withSizeKeepingCentre(36, 5).toFloat();
            g.setColour(textPrimary.withAlpha(0.12f));
            g.fillRoundedRectangle(bar, 2.5f);
            g.setColour(correlationColour(after).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(bar.withWidth(juce::jmax(5.0f, bar.getWidth() * juce::jlimit(0.0f, 1.0f, after))), 2.5f);
        }
        if (! st.isSilent(id))
        {
            inner.removeFromRight(8);
            g.setFont(font(13.0f, true));
            g.setColour(textPrimary.withMultipliedAlpha(alpha));
            g.drawText(formatDelayMs(t->alignment.delayMs), inner.removeFromRight(72), juce::Justification::centredRight);
        }
        else
            inner.removeFromRight(48);
    }
    inner.removeFromRight(6);
    if (editTrack_ == id)
        return;   // the inline editor covers the name
    g.setColour((selected ? textPrimary : textPrimary.withAlpha(0.9f)).withMultipliedAlpha(alpha));
    g.setFont(font(14.0f, selected));
    juce::String name = st.trackName(id);
    if (id == st.thisInstanceId)
    {
        const int w = juce::jmin(textWidth(g.getCurrentFont(), name) + 4, inner.getWidth() - 30);
        g.drawText(name, inner.removeFromLeft(w), juce::Justification::centredLeft, true);
        inner.removeFromLeft(4);
        g.setColour(accent.withMultipliedAlpha(alpha));
        g.setFont(font(9.0f, true).withExtraKerningFactor(0.1f));
        g.drawText("THIS", inner, juce::Justification::centredLeft);
    }
    else
        g.drawText(name, inner, juce::Justification::centredLeft, true);
}

void TrackGroupsPanel::List::paint(juce::Graphics& g)
{
    layoutHits();
    auto& st = owner_.state_;
    auto& a = st.analysis;
    if (hits_.empty())
    {
        auto area = getLocalBounds().reduced(10);
        g.setColour(textFaint);
        g.setFont(font(13.0f));
        g.drawFittedText(st.hasAnalysis() ? "No groups"
                                          : "Insert AlignPro on every mic.\nEach one appears here.",
                         area, juce::Justification::centred, 6);
        return;
    }

    const int w = getWidth();
    for (auto& h : hits_)
    {
        if (h.kind == Kind::GroupHeader)
        {
            const int gi = h.groupIdx;
            const auto& grp = a.groups[(size_t) gi];
            const bool collapsed = owner_.collapsed_.count(gi) > 0;
            const auto colour = groupColour(gi);
            const bool selectedGroup = st.selectedGroupIdx == gi;
            const bool dropTarget = dragging_ && dropGroup_ == gi;
            auto card = h.card;

            g.setColour(selectedGroup ? panelRaised : panelRaised.darker(0.15f));
            g.fillRoundedRectangle(card.toFloat(), 6.0f);
            g.setColour(dropTarget ? accent : (selectedGroup ? borderLight : border));
            g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 6.0f, dropTarget ? 2.0f : 1.0f);
            {
                juce::Path edge;
                edge.addRoundedRectangle((float) card.getX(), (float) card.getY(), 4.0f, (float) card.getHeight(),
                                         3.0f, 3.0f, true, false, true, false);
                g.setColour(colour);
                g.fillPath(edge);
            }
            auto header = h.r.reduced(14, 0);
            auto num = header.removeFromLeft(22);
            g.setColour(colour);
            g.setFont(font(15.0f, true));
            g.drawText(juce::String(gi + 1), num, juce::Justification::centredLeft);
            drawChevron(g, header.removeFromRight(24).toFloat(), ! collapsed, textDim);
            auto nameRow = header.removeFromTop(kHeaderH / 2 + 2).withTrimmedTop(8);
            if (editGroup_ != gi)
            {
                g.setColour(textPrimary);
                g.setFont(font(15.0f, true).withExtraKerningFactor(0.05f));
                g.drawText(st.groupName(gi), nameRow, juce::Justification::centredLeft, true);
            }
            g.setColour(textDim);
            g.setFont(font(11.5f));
            juce::String refName = grp.referenceTrackId >= 0 ? st.trackName(grp.referenceTrackId) : juce::String("none");
            g.drawText(grp.referenceTrackId < 0 ? juce::String("No reference")
                                                : "Lined up with " + refName + (st.isManualReference(gi) ? " (your choice)" : ""),
                       header.withTrimmedBottom(6), juce::Justification::centredLeft, true);
            if (! collapsed && grp.trackIds.empty())
            {
                g.setColour(textFaint);
                g.setFont(font(11.0f));
                g.drawText("Empty. Drag tracks here.",
                           juce::Rectangle<int>(0, h.r.getBottom(), w, kRowH), juce::Justification::centred);
            }
        }
        else if (h.kind == Kind::UngroupedHeader)
        {
            const bool dropTarget = dragging_ && dropGroup_ == -1;
            auto card = h.card;
            g.setColour(panel.darker(0.1f));
            g.fillRoundedRectangle(card.toFloat(), 6.0f);
            g.setColour(dropTarget ? accent : border);
            g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 6.0f, dropTarget ? 2.0f : 1.0f);
            auto header = h.r.reduced(14, 0);
            g.setColour(textDim);
            g.setFont(labelFont());
            g.drawText(st.hasAnalysis() ? "NOT GROUPED" : "TRACKS", header, juce::Justification::centredLeft);
        }
    }
    for (auto& h : hits_)
        if (h.kind == Kind::Track)
            paintTrackRow(g, h, h.groupIdx < 0);

    if (dragging_ && dragTrack_ >= 0)
    {
        auto ghost = juce::Rectangle<int>(w - 40, 26).withCentre(dragPos_).translated(0, -18);
        g.setColour(panelRaised.withAlpha(0.95f));
        g.fillRoundedRectangle(ghost.toFloat(), 5.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(ghost.toFloat().reduced(0.5f), 5.0f, 1.0f);
        g.setColour(textPrimary);
        g.setFont(font(13.0f, true));
        g.drawText(st.trackName(dragTrack_) + "  -  drop on a group", ghost.reduced(10, 0), juce::Justification::centredLeft, true);
    }
}

juce::String TrackGroupsPanel::List::getTooltip()
{
    const auto p = getMouseXYRelative();
    if (dragging_)
        return {};
    if (hitAt(p, Kind::Badge) != nullptr)
        return kReferenceTip;
    if (const auto* h = hitAt(p, Kind::Polarity))
    {
        const auto* t = owner_.state_.track(h->trackId);
        const bool inverted = t != nullptr && t->alignment.polarityInverted;
        if (owner_.state_.advanced)
            return juce::String(inverted ? "Polarity flipped." : "Polarity as recorded.") + " Click to change.";
        if (inverted)
            return "This mic was picking the sound up upside down, so AlignPro flipped its polarity.";
    }
    if (const auto* h = hitAt(p, Kind::Track))
    {
        juce::String s = owner_.state_.trackName(h->trackId) + "\n";
        if (owner_.state_.track(h->trackId) == nullptr)
            s += "Not analysed yet. Press ALIGN ALL.\n";
        else if (owner_.state_.isSilent(h->trackId))
            s += "No audio was heard from this track, so it was left as it is.\n";
        else if (h->groupIdx < 0)
            s += "It does not share a source with another mic, so it was left as it is.\n";
        else if (const auto* t = owner_.state_.track(h->trackId); t != nullptr && ! t->isReference)
            s += "Moved " + formatDelayMs(t->alignment.delayMs) + ". Phase match " + juce::String(t->alignment.correlationBefore, 2)
               + " before, " + juce::String(t->alignment.correlationAfter, 2) + " after.\n";
        s += "Double-click to rename, right-click for more, drag to another group.";
        return s;
    }
    if (const auto* h = hitAt(p, Kind::GroupHeader))
    {
        const auto* g = owner_.state_.group(h->groupIdx);
        const int n = g != nullptr ? (int) g->trackIds.size() : 0;
        return owner_.state_.groupName(h->groupIdx) + ": " + juce::String(n) + (n == 1 ? " mic" : " mics")
             + "\nClick to show it, click the arrow to fold it, right-click to rename or remove it.";
    }
    if (hitAt(p, Kind::UngroupedHeader) != nullptr)
        return "These tracks are not aligned to anything. To align one, drag it onto a group.";
    return {};
}

void TrackGroupsPanel::List::mouseMove(const juce::MouseEvent& e)
{
    int hover = -1;
    if (const auto* h = hitAt(e.getPosition(), Kind::Track))
        hover = h->trackId;
    if (hover != hoverTrack_)
    {
        hoverTrack_ = hover;
        repaint();
    }
}

void TrackGroupsPanel::List::mouseExit(const juce::MouseEvent&)
{
    hoverTrack_ = -1;
    repaint();
}

void TrackGroupsPanel::List::mouseDown(const juce::MouseEvent& e)
{
    if (editor_.isVisible())
        endEdit(true);
    const auto p = e.getPosition();
    dragTrack_ = -1;
    dragging_ = false;
    dropGroup_ = -2;
    if (const auto* h = owner_.state_.advanced ? hitAt(p, Kind::Polarity) : nullptr; h != nullptr && ! e.mods.isPopupMenu())
    {
        if (auto* t = owner_.state_.track(h->trackId))
            if (owner_.onPolarityToggled)
                owner_.onPolarityToggled(h->trackId, ! t->alignment.polarityInverted);
        return;
    }
    if (const auto* h = hitAt(p, Kind::GroupHeader))
    {
        if (e.mods.isPopupMenu())
        {
            showGroupMenu(*h);
            return;
        }
        const int groupIdx = h->groupIdx;   // copy: callbacks may relayout
        if (p.x > getWidth() - 44)          // the arrow folds; the rest of the header selects
        {
            if (owner_.collapsed_.count(groupIdx)) owner_.collapsed_.erase(groupIdx);
            else owner_.collapsed_.insert(groupIdx);
        }
        else if (owner_.onTrackSelected)
        {
            const auto* g = owner_.state_.group(groupIdx);
            owner_.onTrackSelected(g != nullptr && ! g->trackIds.empty() ? g->trackIds.front() : -1, groupIdx);
        }
        owner_.refresh();
        return;
    }
    if (const auto* h = hitAt(p, Kind::Track))
    {
        const Hit hit = *h;   // copy: callbacks may relayout
        if (owner_.onTrackSelected)
            owner_.onTrackSelected(hit.trackId, hit.groupIdx);
        if (e.mods.isPopupMenu())
            showTrackMenu(hit);
        else
            dragTrack_ = hit.trackId;
    }
}

void TrackGroupsPanel::List::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (const auto* h = hitAt(e.getPosition(), Kind::Track))
        beginEdit(*h);
    else if (const auto* gh = hitAt(e.getPosition(), Kind::GroupHeader))
        beginEdit(*gh);
}

void TrackGroupsPanel::List::mouseDrag(const juce::MouseEvent& e)
{
    if (dragTrack_ < 0)
        return;
    if (! dragging_ && e.getDistanceFromDragStart() < 6)
        return;
    dragging_ = true;
    dragPos_ = e.getPosition();
    dropGroup_ = groupCardAt(dragPos_);
    repaint();
}

void TrackGroupsPanel::List::mouseUp(const juce::MouseEvent& e)
{
    if (dragging_ && dragTrack_ >= 0)
    {
        const int target = groupCardAt(e.getPosition());
        const int trackId = dragTrack_;
        const auto* t = owner_.state_.track(trackId);
        const int currentGroup = t != nullptr ? t->groupIndex : -1;
        if (target >= 0 && target != currentGroup && owner_.onMoveTrack)
            owner_.onMoveTrack(trackId, target);
        else if (target == -1 && currentGroup >= 0 && owner_.onRemoveFromGroup)
            owner_.onRemoveFromGroup(trackId);
    }
    dragging_ = false;
    dragTrack_ = -1;
    dropGroup_ = -2;
    repaint();
}

void TrackGroupsPanel::List::beginEdit(const Hit& h)
{
    editTrack_ = h.kind == Kind::Track ? h.trackId : -1;
    editGroup_ = h.kind == Kind::GroupHeader ? h.groupIdx : -1;
    juce::Rectangle<int> r = h.nameRect;
    juce::String text = h.kind == Kind::Track ? owner_.state_.trackName(h.trackId)
                                              : juce::String(owner_.state_.group(h.groupIdx)->name);
    if (h.kind == Kind::GroupHeader && text.isEmpty())
        text = "Group " + juce::String(h.groupIdx + 1);
    editor_.setBounds(r);
    editor_.setText(text, false);
    editor_.setVisible(true);
    editor_.toFront(true);
    editor_.grabKeyboardFocus();
    editor_.selectAll();
    repaint();
}

void TrackGroupsPanel::List::endEdit(bool commit)
{
    if (! editor_.isVisible())
        return;
    const auto text = editor_.getText().trim();
    const int trackId = editTrack_, groupIdx = editGroup_;
    editor_.setVisible(false);
    editTrack_ = editGroup_ = -1;
    if (commit && text.isNotEmpty())
    {
        if (trackId >= 0 && owner_.onRenameTrack && text != owner_.state_.trackName(trackId))
            owner_.onRenameTrack(trackId, text);
        else if (groupIdx >= 0 && owner_.onRenameGroup)
            owner_.onRenameGroup(groupIdx, text);
    }
    repaint();
}

void TrackGroupsPanel::List::showGroupMenu(const Hit& h)
{
    juce::PopupMenu m;
    m.addSectionHeader(owner_.state_.groupName(h.groupIdx));
    m.addItem(1, "Rename group");
    m.addItem(2, "Remove group");
    m.addSeparator();
    m.addItem(3, owner_.collapsed_.count(h.groupIdx) ? "Expand" : "Collapse");
    const int groupIdx = h.groupIdx;
    const Hit hit = h;
    juce::Component::SafePointer<List> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
                        juce::Rectangle<int>(juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition())),
                    [safe, groupIdx, hit](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        auto& o = safe->owner_;
                        if (result == 1) safe->beginEdit(hit);
                        else if (result == 2 && o.onRemoveGroup) o.onRemoveGroup(groupIdx);
                        else if (result == 3)
                        {
                            if (o.collapsed_.count(groupIdx)) o.collapsed_.erase(groupIdx);
                            else o.collapsed_.insert(groupIdx);
                            o.refresh();
                        }
                    });
}

void TrackGroupsPanel::List::showTrackMenu(const Hit& h)
{
    juce::PopupMenu m;
    const auto* t = owner_.state_.track(h.trackId);
    const bool ungrouped = h.groupIdx < 0;
    m.addSectionHeader(owner_.state_.trackName(h.trackId));
    m.addItem(4, "Rename...");
    if (! ungrouped)
        m.addItem(1, "Use as reference", t != nullptr && ! t->isReference);
    m.addItem(2, "Flip polarity", t != nullptr && ! t->isReference && ! ungrouped, t != nullptr && t->alignment.polarityInverted);
    juce::PopupMenu move;
    auto& groups = owner_.state_.analysis.groups;
    for (size_t gi = 0; gi < groups.size(); ++gi)
        move.addItem(100 + (int) gi, juce::String((int) gi + 1) + "  " + owner_.state_.groupName((int) gi), (int) gi != h.groupIdx);
    if (! groups.empty())
        move.addSeparator();
    move.addItem(99, "New group");
    m.addSubMenu(ungrouped ? "Add to group..." : "Move to group", move);
    if (! ungrouped)
        m.addItem(3, "Remove from group");

    const int trackId = h.trackId;
    const int groupIdx = h.groupIdx;
    const Hit hit = h;
    juce::Component::SafePointer<List> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
                        juce::Rectangle<int>(juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition())),
                    [safe, trackId, groupIdx, hit](int result)
                    {
                        if (safe == nullptr || result == 0)
                            return;
                        auto& o = safe->owner_;
                        if (result == 1 && o.onSetReference) o.onSetReference(groupIdx, trackId);
                        else if (result == 2 && o.onPolarityToggled)
                        {
                            const auto* t = o.state_.track(trackId);
                            o.onPolarityToggled(trackId, t == nullptr || ! t->alignment.polarityInverted);
                        }
                        else if (result == 3 && o.onRemoveFromGroup) o.onRemoveFromGroup(trackId);
                        else if (result == 4) safe->beginEdit(hit);
                        else if (result == 99 && o.onMoveTrack) o.onMoveTrack(trackId, -1);   // -1 = new group
                        else if (result >= 100 && o.onMoveTrack) o.onMoveTrack(trackId, result - 100);
                    });
}

} // namespace alignpro_plugin
