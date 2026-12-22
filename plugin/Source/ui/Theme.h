// Shared colours, fonts and drawing helpers for the AlignPro editor (docs/UI_BRIEF.md).
// The editor is designed at a fixed 1280 x 800 canvas and scaled with an AffineTransform,
// so all sizes here are in design pixels.
#pragma once
#include <alignpro/Engine.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>

namespace alignpro_plugin {
namespace theme {

constexpr int kDesignWidth  = 1280;
constexpr int kDesignHeight = 800;

inline const juce::Colour background  { 0xff0b1220 };
inline const juce::Colour panel       { 0xff111a2b };
inline const juce::Colour panelRaised { 0xff16213a };
inline const juce::Colour border      { 0xff1e2a3d };
inline const juce::Colour borderLight { 0xff2a3a52 };
inline const juce::Colour accent      { 0xff3aa0ff };
inline const juce::Colour accentDeep  { 0xff2f8be6 };
inline const juce::Colour green       { 0xff4cd964 };
inline const juce::Colour amber       { 0xfff0a63a };
inline const juce::Colour red         { 0xffe5484d };
inline const juce::Colour purple      { 0xffa06bff };
inline const juce::Colour teal        { 0xff2ec4b6 };
inline const juce::Colour textPrimary        { 0xffffffff };
inline const juce::Colour textDim     { 0xff9aa7b8 };
inline const juce::Colour textFaint   { 0xff5d6b80 };
inline const juce::Colour waveBefore  { 0xff7c8798 };
inline const juce::Colour grid        { 0xff1a2538 };

/// Colour of group card left edges: 1 cyan, 2 purple, 3 teal, 4 amber, then repeat.
juce::Colour groupColour(int groupIndex);
/// Correlation colour: red (-1) -> amber (0.3) -> green (1).
juce::Colour correlationColour(float value);

juce::Font font(float height, bool bold = false);
juce::Font labelFont();   ///< tiny small-caps style label (11 px bold, tracked)
/// Width of a string in the given font, in pixels.
int textWidth(const juce::Font& f, const juce::String& s);

/// Panel frame: filled rounded rect with 1 px border.
void drawPanel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill = panel, float corner = 8.0f);
/// Panel title in small caps + "i" info circle. Returns the remaining content area.
juce::Rectangle<int> drawPanelTitle(juce::Graphics& g, juce::Rectangle<int> panelBounds, const juce::String& title);
void drawInfoCircle(juce::Graphics& g, juce::Rectangle<float> r);
/// Circular target / crosshair icon.
void drawTargetIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float stroke = 1.6f);
/// Three horizontal sliders icon.
void drawSlidersIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);
/// Small waveform glyph.
void drawWaveGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);
/// Polarity symbol (circle with a slash).
void drawPolarityGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float stroke = 1.6f);
void drawChevron(juce::Graphics& g, juce::Rectangle<float> r, bool pointingDown, juce::Colour colour);
void drawGearIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);
/// Curved arrow pointing back to the left (undo).
void drawUndoIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);
/// Partial ring used as a spinner; `angle` in radians rotates it.
void drawSpinner(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float angle);
void drawCheckCircle(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);
/// Small pencil (edit) icon.
void drawPencilIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour);

juce::String formatDelayMs(double ms, bool showPlus = true);

/// Placeholder textPrimary drawn centred in an empty panel.
void drawPlaceholder(juce::Graphics& g, juce::Rectangle<int> area,
                     const juce::String& textPrimary = "No analysis. Press ALIGN ALL.");

/// Text shown wherever nothing has been analysed yet.
inline const char* const kNotAnalysedHint = "No analysis. Press ALIGN ALL.";

} // namespace theme

/// Base class for framed panels with a title and info circle. Hovering the "i" circle (or the
/// title next to it) shows `info` as a tooltip.
class PanelComponent : public juce::Component, public juce::TooltipClient {
public:
    explicit PanelComponent(juce::String title, juce::String info = {})
        : title_(std::move(title)), info_(std::move(info)) {}
    void paint(juce::Graphics& g) override;
    juce::Rectangle<int> contentArea() const;
    const juce::String& title() const { return title_; }
    void setInfo(juce::String info) { info_ = std::move(info); }
    juce::String getTooltip() override;

protected:
    /// Override to draw inside the content area (called after the frame + title).
    virtual void paintContent(juce::Graphics&, juce::Rectangle<int>) {}
    /// Override to draw in the title row to the right of the title (legends etc.).
    virtual void paintTitleExtras(juce::Graphics&, juce::Rectangle<int>) {}
    /// Area of the title text + info circle (local coordinates).
    juce::Rectangle<int> titleHitArea() const;

private:
    juce::String title_, info_;
};

/// Editor-side display model shared by every panel. Owned by the editor.
struct UiState {
    struct Instance { int id = -1; juce::String name; };

    alignpro::SessionAnalysis analysis;
    std::vector<bool> manualReference;   ///< per group: the user chose the reference
    std::vector<Instance> instances;     ///< every registered plugin instance (analysed or not)
    int  selectedTrackId  = -1;
    int  selectedGroupIdx = -1;
    bool advanced         = false;   ///< Advanced toggle: inspector, views, manual grouping
    bool listenBefore     = false;   ///< the session currently plays unaligned
    bool araActive        = false;   ///< audio is read from the DAW's clips, no playback needed
    float listenSeconds   = 0.0f;    ///< audio heard so far (shortest instance with signal)
    int  readyCount       = 0;       ///< instances that have audio to analyse
    std::vector<int> silentIds;      ///< delivered no audio to the last analysis
    bool unitsSamples     = false;   ///< delay override box in samples instead of ms
    int  thisInstanceId   = -1;

    const alignpro::TrackAnalysis* track(int trackId) const;
    const alignpro::TrackAnalysis* selectedTrack() const { return track(selectedTrackId); }
    const alignpro::TrackGroup* group(int idx) const;
    /// Name from the analysis, else from the instance registry, else "Track <id>".
    juce::String trackName(int trackId) const;
    bool hasAnalysis() const { return ! analysis.tracks.empty(); }
    bool isSilent(int trackId) const { return std::find(silentIds.begin(), silentIds.end(), trackId) != silentIds.end(); }
    bool hasInstance(int trackId) const;
    bool isManualReference(int groupIdx) const;
    /// Registered instances that belong to no group (registration order).
    std::vector<int> ungroupedIds() const;
    /// Display name of a group ("KICK" or "GROUP 2").
    juce::String groupName(int groupIdx) const;
};

} // namespace alignpro_plugin
