#include "TrackGroupsPanel.h"

namespace alignpro_plugin {

using namespace theme;

namespace {
constexpr int kHeaderH = 52;
constexpr int kRowH    = 40;
constexpr int kCardGap = 10;
constexpr int kCardPad = 8;
} // namespace

TrackGroupsPanel::TrackGroupsPanel(const UiState& state) : state_(state)
{
    addAndMakeVisible(viewport_);
    viewport_.setViewedComponent(&list_, false);
    viewport_.setScrollBarsShown(true, false, true, false);
    viewport_.setScrollBarThickness(6);
    addAndMakeVisible(addButton);
    addAndMakeVisible(addGroupButton);
    addGroupButton.getProperties().set("style", "outline");
    addButton.onClick = [this] { if (onAddGroup) onAddGroup(); };
    addGroupButton.onClick = [this] { if (onAddGroup) onAddGroup(); };
}

void TrackGroupsPanel::paint(juce::Graphics& g)
{
    drawPanel(g, getLocalBounds().toFloat());
    drawPanelTitle(g, getLocalBounds(), "Track Groups");
}

void TrackGroupsPanel::resized()
{
    auto r = getLocalBounds();
    addButton.setBounds(r.removeFromTop(38).removeFromRight(44).withSizeKeepingCentre(28, 28));
    addGroupButton.setBounds(r.removeFromBottom(58).reduced(14, 10));
    viewport_.setBounds(r.reduced(12, 0).withTrimmedTop(2));
    refresh();
}

void TrackGroupsPanel::refresh()
{
    list_.setSize(viewport_.getMaximumVisibleWidth(), juce::jmax(viewport_.getHeight(), list_.preferredHeight()));
    list_.repaint();
    repaint();
}

// ---- List ------------------------------------------------------------------------------------------

int TrackGroupsPanel::List::preferredHeight() const
{
    int h = 0;
    for (size_t gi = 0; gi < owner_.state_.analysis.groups.size(); ++gi)
    {
        h += kHeaderH;
        if (owner_.collapsed_.count((int) gi) == 0)
            h += (int) owner_.state_.analysis.groups[gi].trackIds.size() * kRowH + kCardPad;
        h += kCardGap;
    }
    return h;
}

void TrackGroupsPanel::List::layoutHits()
{
    hits_.clear();
    int y = 0;
    const int w = getWidth();
    auto& a = owner_.state_.analysis;
    for (size_t gi = 0; gi < a.groups.size(); ++gi)
    {
        Hit header;
        header.groupIdx = (int) gi;
        header.header = true;
        header.r = { 0, y, w, kHeaderH };
        hits_.push_back(header);
        y += kHeaderH;
        if (owner_.collapsed_.count((int) gi) == 0)
        {
            for (int id : a.groups[gi].trackIds)
            {
                Hit row;
                row.groupIdx = (int) gi;
                row.trackId = id;
                row.r = { 0, y, w, kRowH };
                hits_.push_back(row);
                Hit pol = row;
                pol.polarity = true;
                pol.r = juce::Rectangle<int>(w - 40, y, 36, kRowH);
                hits_.push_back(pol);
                y += kRowH;
            }
            y += kCardPad;
        }
        y += kCardGap;
    }
}

void TrackGroupsPanel::List::paint(juce::Graphics& g)
{
    layoutHits();
    auto& st = owner_.state_;
    auto& a = st.analysis;
    if (a.groups.empty())
    {
        drawPlaceholder(g, getLocalBounds(), st.hasAnalysis() ? "No groups - add one with +" : "Press ALIGN ALL to analyse");
        return;
    }

    int y = 0;
    const int w = getWidth();
    for (size_t gi = 0; gi < a.groups.size(); ++gi)
    {
        const auto& grp = a.groups[gi];
        const bool collapsed = owner_.collapsed_.count((int) gi) > 0;
        const int rows = collapsed ? 0 : (int) grp.trackIds.size();
        const int cardH = kHeaderH + (collapsed ? 0 : rows * kRowH + kCardPad);
        auto card = juce::Rectangle<int>(0, y, w, cardH);
        const auto colour = groupColour((int) gi);
        const bool selectedGroup = st.selectedGroupIdx == (int) gi;

        g.setColour(selectedGroup ? panelRaised : panelRaised.darker(0.15f));
        g.fillRoundedRectangle(card.toFloat(), 6.0f);
        g.setColour(selectedGroup ? borderLight : border);
        g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 6.0f, 1.0f);
        // coloured left edge
        {
            juce::Path edge;
            edge.addRoundedRectangle((float) card.getX(), (float) card.getY(), 4.0f, (float) card.getHeight(),
                                     3.0f, 3.0f, true, false, true, false);
            g.setColour(colour);
            g.fillPath(edge);
        }

        // header
        auto header = juce::Rectangle<int>(0, y, w, kHeaderH).reduced(14, 0);
        auto num = header.removeFromLeft(22);
        g.setColour(colour);
        g.setFont(font(15.0f, true));
        g.drawText(juce::String((int) gi + 1), num, juce::Justification::centredLeft);
        drawChevron(g, header.removeFromRight(24).toFloat(), ! collapsed, textDim);
        auto nameRow = header.removeFromTop(kHeaderH / 2 + 2).withTrimmedTop(8);
        g.setColour(textPrimary);
        g.setFont(font(15.0f, true).withExtraKerningFactor(0.05f));
        juce::String gname = grp.name.empty() ? "GROUP " + juce::String((int) gi + 1) : juce::String(grp.name).toUpperCase();
        g.drawText(gname, nameRow, juce::Justification::centredLeft);
        g.setColour(textDim);
        g.setFont(font(11.5f));
        juce::String refName = grp.referenceTrackId >= 0 ? st.trackName(grp.referenceTrackId) : juce::String("none");
        g.drawText("Reference: " + refName, header.withTrimmedBottom(6), juce::Justification::centredLeft);

        // rows
        if (! collapsed)
        {
            int ry = y + kHeaderH;
            for (int id : grp.trackIds)
            {
                auto row = juce::Rectangle<int>(0, ry, w, kRowH);
                const auto* t = st.track(id);
                const bool selected = st.selectedTrackId == id;
                const bool hovered = hoverTrack_ == id;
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
                const bool isRef = t != nullptr && t->isReference;
                const bool inverted = t != nullptr && t->alignment.polarityInverted;
                auto polArea = inner.removeFromRight(24).withSizeKeepingCentre(18, 18).toFloat();
                drawPolarityGlyph(g, polArea, inverted ? accent : textFaint, inverted ? 2.0f : 1.4f);
                inner.removeFromRight(10);

                drawWaveGlyph(g, inner.removeFromLeft(16).withSizeKeepingCentre(14, 14).toFloat(), textDim);
                inner.removeFromLeft(10);

                juce::String corr = t != nullptr ? juce::String(isRef ? t->alignment.correlationScore : t->alignment.correlationAfter, 2) : "--";
                if (t != nullptr && isRef && t->alignment.correlationScore <= 0.0f)
                    corr = "REF";
                auto corrArea = inner.removeFromRight(40);
                g.setFont(font(13.0f, true));
                g.setColour(t != nullptr ? correlationColour(isRef ? 1.0f : t->alignment.correlationAfter) : textFaint);
                if (corr == "REF") g.setColour(textDim);
                g.drawText(corr, corrArea, juce::Justification::centredRight);

                auto delayArea = inner.removeFromRight(74);
                g.setFont(font(13.0f, true));
                if (t != nullptr && ! isRef)
                {
                    g.setColour(textPrimary);
                    g.drawText(formatDelayMs(t->alignment.delayMs), delayArea, juce::Justification::centredRight);
                }
                else
                {
                    g.setColour(textDim);
                    g.drawText("0.00 ms", delayArea, juce::Justification::centredRight);
                }

                if (isRef)
                {
                    auto badge = inner.removeFromRight(34).withSizeKeepingCentre(32, 16).toFloat();
                    g.setColour(accentDeep);
                    g.fillRoundedRectangle(badge, 8.0f);
                    g.setColour(textPrimary);
                    g.setFont(font(9.5f, true).withExtraKerningFactor(0.1f));
                    g.drawText("REF", badge.toNearestInt(), juce::Justification::centred);
                    inner.removeFromRight(6);
                }
                g.setColour(selected ? textPrimary : textPrimary.withAlpha(0.9f));
                g.setFont(font(14.0f, selected));
                g.drawText(st.trackName(id), inner, juce::Justification::centredLeft, true);
                ry += kRowH;
            }
        }
        y += cardH + kCardGap;
    }
}

void TrackGroupsPanel::List::mouseMove(const juce::MouseEvent& e)
{
    int hover = -1;
    for (auto& h : hits_)
        if (! h.header && ! h.polarity && h.r.contains(e.getPosition()))
            hover = h.trackId;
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
    // polarity glyphs are tested first (they overlap rows)
    for (auto& h : hits_)
        if (h.polarity && h.r.contains(e.getPosition()))
        {
            if (auto* t = owner_.state_.track(h.trackId))
                if (owner_.onPolarityToggled)
                    owner_.onPolarityToggled(h.trackId, ! t->alignment.polarityInverted);
            return;
        }
    for (auto& h : hits_)
    {
        if (! h.r.contains(e.getPosition()))
            continue;
        if (h.header)
        {
            if (owner_.collapsed_.count(h.groupIdx)) owner_.collapsed_.erase(h.groupIdx);
            else owner_.collapsed_.insert(h.groupIdx);
            if (owner_.onTrackSelected)
            {
                const auto* g = owner_.state_.group(h.groupIdx);
                owner_.onTrackSelected(g != nullptr && ! g->trackIds.empty() ? g->trackIds.front() : -1, h.groupIdx);
            }
            owner_.refresh();
            return;
        }
        if (owner_.onTrackSelected)
            owner_.onTrackSelected(h.trackId, h.groupIdx);
        if (e.mods.isPopupMenu())
            showTrackMenu(h);
        return;
    }
}

void TrackGroupsPanel::List::showTrackMenu(const Hit& h)
{
    juce::PopupMenu m;
    const auto* t = owner_.state_.track(h.trackId);
    m.addSectionHeader(owner_.state_.trackName(h.trackId));
    m.addItem(1, "Set as reference", t != nullptr && ! t->isReference);
    m.addItem(2, "Invert polarity", true, t != nullptr && t->alignment.polarityInverted);
    juce::PopupMenu move;
    auto& groups = owner_.state_.analysis.groups;
    for (size_t gi = 0; gi < groups.size(); ++gi)
    {
        juce::String name = groups[gi].name.empty() ? "Group " + juce::String((int) gi + 1)
                                                    : juce::String((int) gi + 1) + "  " + juce::String(groups[gi].name);
        move.addItem(100 + (int) gi, name, (int) gi != h.groupIdx);
    }
    move.addSeparator();
    move.addItem(99, "New group");
    m.addSubMenu("Move to group", move);

    const int trackId = h.trackId;
    const int groupIdx = h.groupIdx;
    juce::Component::SafePointer<List> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(
                        juce::Rectangle<int>(juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition())),
                    [safe, trackId, groupIdx](int result)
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
                        else if (result == 99 && o.onAddGroup && o.onMoveTrack)
                        {
                            o.onAddGroup();
                            o.onMoveTrack(trackId, (int) o.state_.analysis.groups.size() - 1);
                        }
                        else if (result >= 100 && o.onMoveTrack) o.onMoveTrack(trackId, result - 100);
                    });
}

} // namespace alignpro_plugin
