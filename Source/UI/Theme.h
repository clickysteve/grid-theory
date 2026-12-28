// Theme.h
//
// One place for every colour, corner radius, note style and typeface the
// editor paints with. Paint code reads `ui::theme()` instead of hardcoding
// ARGB values, so a whole visual direction is a single Theme struct.
//
// Themes are selected per process (Settings > Display > Theme, persisted in
// the app properties, not the project). Switching calls ui::setTheme(), which
// clears the typeface caches; the editor then re-applies LookAndFeel colours
// and repaints (GridTheoryEditor::applyTheme).
//
// The Classic theme reproduces the pre-theme look exactly; it is the
// reference the others are compared against (tools/ui-snapshot renders the
// real editor per theme).

#pragma once

#include <JuceHeader.h>
#include <array>

namespace gridtheory::ui
{

// How a note cell is drawn in the Act grid.
enum class NoteStyle
{
    Gloss,    // Classic: velocity as alpha, top highlight, darker gate tail
    Block     // 1-bit: solid pad; soft notes a hollow 2px frame; inverts under the playhead
};

// How buttons / chips are drawn by the LookAndFeel.
enum class ButtonStyle
{
    Chip,     // Classic: filled rounded rect + 1px border
    Outline   // 1-bit: square 1px frame on paper; on / pressed = inverted; disabled = no frame
};

// Embedded typefaces (Resources/Fonts, all SIL OFL). System = JUCE default.
enum class Face
{
    System,
    Tiny5,                          // pixel faces (1-bit themes): sizes are
    Silkscreen, SilkscreenBold,     // snapped to whole font pixels
    ArchivoBold, ArchivoWide,       // the bold look: text and wordmark
    Impact   // by name, system-installed (Classic logo)
};

enum class Role
{
    Ui,       // general text: buttons, labels, menus
    Mono,     // numbers, step indices, values
    Caption,  // small group captions (MODE, VIEW, COND ...)
    Display   // the wordmark
};

struct Theme
{
    const char* name = "Classic";

    // ---- surfaces ---------------------------------------------------------
    juce::Colour windowBg      { 0xFF1A1A1A };  // editor + grid component background
    juce::Colour railBg        { 0xFF131313 };
    juce::Colour toolbarBg     { 0xFF151515 };  // settings row under the top bar
    juce::Colour inset         { 0xFF141414 };  // recessed strips, banners, text boxes
    juce::Colour arrangeBg     { 0xFF111111 };  // Song / Block strips
    juce::Colour panelBg       { 0xFF181818 };  // settings modal
    juce::Colour cardBg        { 0xFF161616 };  // LFO slot cards
    juce::Colour divider       { 0xFF2A2A2A };
    juce::Colour dividerSoft   { 0xFF2E2E2E };
    juce::Colour overlay       { 0x99000000 };

    // ---- controls ---------------------------------------------------------
    juce::Colour control       { 0xFF242424 };
    juce::Colour controlBorder { 0xFF383838 };
    juce::Colour controlText   { 0xFFCCCCCC };
    juce::Colour controlOn     { 0xFFFF5A3C };
    juce::Colour controlOnText { 0xFF1A1A1A };
    juce::Colour controlDisabled { 0xFF1D1D1D };
    juce::Colour glyph         { 0xFFD8D8D8 };  // vector glyphs on rail buttons
    juce::Colour menuBg        { 0xFF1E1E1E };
    juce::Colour menuText      { 0xFFD0D0D0 };
    juce::Colour menuOutline   { 0xFF3A3A3A };
    juce::Colour sliderTrack   { 0xFF4A4A4A };
    juce::Colour sliderBg      { 0xFF2A2A2A };

    // ---- text -------------------------------------------------------------
    juce::Colour text          { 0xFFD0D0D0 };
    juce::Colour textStrong    { 0xFFE0E0E0 };
    juce::Colour textMuted     { 0xFFA8A8A8 };
    juce::Colour textDim       { 0xFF8E8E8E };
    juce::Colour caption       { 0xFF989898 };
    juce::Colour textFaint     { 0xFF808080 };

    // ---- accent / signal --------------------------------------------------
    juce::Colour accent        { 0xFFFF5A3C };  // wordmark, active tabs, focus
    juce::Colour onAccent      { 0xFF1A1A1A };
    juce::Colour ledOff        { 0xFF2A2A2A };
    juce::Colour ledTransport  { 0xFF4ADB6C };
    juce::Colour ledMidi       { 0xFFFF9C3C };

    // ---- grid -------------------------------------------------------------
    juce::Colour gridBg        { 0xFF1E1E1E };
    juce::Colour gridAlt       { 0xFF1C1C1C };
    juce::Colour gridLine      { 0xFF3E3E3E };
    juce::Colour beatLine      { 0xFF5E5E5E };
    juce::Colour octaveLine    { 0xFF6A6A6A };
    juce::Colour rowLabel      { 0xFF999999 };
    juce::Colour rowLabelStrong{ 0xFFDDDDDD };
    juce::Colour laneName      { 0xFFCCCCCC };
    juce::Colour shade         { 0xFF000000 };  // muted steps / past-lane-end cells (alpha applied)
    juce::Colour playheadFill  { 0x1AFF5A3C };
    juce::Colour playheadGlow  { 0xFFFF5A3C };
    juce::Colour playheadCore  { 0xFFFFA88C };
    juce::Colour lanePlayhead  { 0xFFFF8A6C };

    // ---- notes ------------------------------------------------------------
    juce::Colour noteMono      { 0xFF4DD8E6 };
    juce::Colour notePoly      { 0xFFF5CB3A };
    juce::Colour noteArp       { 0xFFFF7A3C };
    juce::Colour noteChord     { 0xFF7DD46A };
    juce::Colour noteDrum      { 0xFFE53935 };  // the Drum mode button (lanes have their own)
    juce::Colour noteTail      { 0xB31A1A1A };  // gate cut overlay
    juce::Colour noteInk       { 0xFF1A1A1A };  // glyphs drawn on top of a note
    juce::Colour ratchet       { 0xFFFAC775 };
    juce::Colour plock         { 0xFF85B7EB };
    juce::Colour plockRing     { 0xFF0A1A2A };
    juce::Colour selection     { 0xFF57C7FF };
    juce::Colour tagBg         { 0xEE101010 };
    juce::Colour tagText       { 0xFFFFFFFF };
    bool         customHueShift = true;         // tint ratcheted / locked steps

    // Factory drum-lane colours, slot for slot with ensureDrumLanes():
    // Kick, Snare, HH-C, HH-O, Tom-L, Tom-R, FX, Clap, Crash, Ride.
    std::array<juce::uint32, 10> lanes { 0xFFE53935, 0xFF43A047, 0xFFFB8C00, 0xFFFDD835,
                                         0xFF1E3A8A, 0xFF8E24AA, 0xFFE91E63, 0xFFFFFFFF,
                                         0xFF00BCD4, 0xFF9E9E9E };

    // ---- step conditions --------------------------------------------------
    juce::Colour condRatio     { 0xFFE8A33A };
    juce::Colour condPercent   { 0xFF5BA8E6 };
    juce::Colour condPrev      { 0xFF6CC46C };
    juce::Colour condNotPrev   { 0xFFE0706A };
    juce::Colour condOnce      { 0xFFB58AE6 };
    juce::Colour condFirst     { 0xFF4FC1B5 };
    juce::Colour condFill      { 0xFFF0D24A };
    juce::Colour condNotFill   { 0xFFB0B0B0 };
    juce::Colour condText      { 0xFF141414 };
    juce::Colour condRecurrence { 0xFF9B7BE0 };
    juce::Colour chanceLock    { 0xFF9B7BE0 };  // seeded-chance lock mark
    juce::Colour trigMark      { 0xFF85B7EB };
    bool         condOutlined  = false;         // pills as outlines + coloured text

    // ---- arrangement (Song / Block / Acts) --------------------------------
    juce::Colour blockStamp     { 0xFFFF5A3C };
    juce::Colour blockStampText { 0xFF1A1A1A };
    juce::Colour songStamp      { 0xFF7DD46A };
    juce::Colour songStampText  { 0xFF0F1A0F };
    bool         stampsOutlined = false;        // stamped cells as outlines instead of fills
    juce::Colour cellEmpty      { 0xFF3E3E3E };
    juce::Colour cellNumber     { 0xFF9C9C9C };
    juce::Colour cellPlayhead   { 0xFFF5CB3A };
    juce::Colour trigText       { 0xFF85B7EB };
    juce::Colour cellLock       { 0xFFFFC46B };  // per-cell transpose / lock tag
    juce::Colour cellFade       { 0x8C0A0A0A };  // overlay on cells past the Block/Song length
    juce::Colour blankCell      { 0xFF181818 };
    juce::Colour blankOutline   { 0xFF3A3A3A };
    juce::Colour blankGlyph     { 0xFF555555 };
    juce::Colour chipFill       { 0xFF242424 };
    juce::Colour chipOutline    { 0xFF4A4A4A };
    juce::Colour chipLabel      { 0xFFBBBBBB };
    juce::Colour badgeBg        { 0xFF23404F };
    juce::Colour badgeText      { 0xFF7FD4FF };
    juce::Colour actsBg         { 0xFF1A1A1A };
    juce::Colour actInUseFill   { 0xFF2E1F1B };
    juce::Colour actInUseLine   { 0xFFFF5A3C };
    juce::Colour actInUseText   { 0xFFE8A58C };
    juce::Colour actCurrent     { 0xFFFF5A3C };
    juce::Colour actCurrentText { 0xFF1A1A1A };
    juce::Colour arpBarBg       { 0xFF181512 };
    juce::Colour chordBarBg     { 0xFF181712 };
    juce::Colour arpAccent      { 0xFFFF5A3C };
    juce::Colour chordAccent    { 0xFFF5CB3A };
    juce::Colour bannerText     { 0xFFE8B088 };
    juce::Colour variationLine  { 0xFFFF8A3C };
    juce::Colour variationText  { 0xFFFFB27A };

    // ---- geometry ---------------------------------------------------------
    float controlRadius = 5.0f;
    float cellRadius    = 3.0f;    // Song / Block / Acts / pills
    float noteRadius    = 2.0f;
    float panelRadius   = 6.0f;
    NoteStyle   noteStyle   = NoteStyle::Gloss;
    ButtonStyle buttonStyle = ButtonStyle::Chip;
    bool  dashedEmptyCells = true;

    // 1-bit mode (Atari ST / GEM): no greys or in-between shades. Solid
    // ruled grid, solid pads, a lit playhead column that inverts the notes,
    // 2px ink frames on a desktop colour, GEM title bars on Song / Block.
    bool  oneBit        = false;
    // oneBit only: the plain bold lettering look (see boldLook()). No window
    // frames, title bars or captions; joined buttons; big view names.
    bool  bold          = false;
    juce::Colour desktop { 0xFF000000 };  // behind the panels (oneBit only)

    // ---- type -------------------------------------------------------------
    Face  uiFace        = Face::System;
    Face  uiBoldFace    = Face::System;
    Face  monoFace      = Face::System;
    Face  captionFace   = Face::System;
    Face  displayFace   = Face::Impact;
    float displaySize   = 26.0f;
    float captionKerning = 0.0f;   // extra tracking for captions, in em
    float displayKerning = 0.0f;
    bool  displayUpper  = true;    // "GRID THEORY" vs "Grid Theory"
    juce::Colour displayColour { 0xFFFF5A3C };
    bool  displayMark   = false;   // small signal square before the wordmark
};

int               numThemes();
const char*       themeName (int index);
const Theme&      theme();
int               themeIndex();

// How the flat (oneBit) themes are drawn: big plain lettering (the default) or
// the older pixel lettering with framed windows. Per machine, like the theme.
// Callers re-apply the theme (GridTheoryEditor::applyTheme) after changing it.
bool              pixelLook();
void              setPixelLook (bool on, bool save = true);
inline bool       boldLook() { return theme().bold; }
void              setTheme (int index);   // message thread only

// Theme choice persisted per machine (user app-data folder). The load runs
// once per process and is skipped if setTheme() was already called (the
// snapshot tool picks its theme explicitly).
void              loadSavedThemeOnce();
void              saveThemeChoice (int index);

// Whether the grid marks the silent rest of the step after a short note (a
// thin line in the 1-bit themes, a faded tail in Classic). Off by default:
// the pad just stops where the sound does. Per machine, like the theme;
// loaded by loadSavedThemeOnce().
bool              showNoteGaps();
void              setShowNoteGaps (bool on, bool save = true);

// Lines inside each step of the Act grid: how many parts they cut a step
// into (1 = no lines, 2..4). Note ends snap to them. Per machine, as above.
int               stepLines();
void              setStepLines (int parts, bool save = true);

// What a click on a note does: remove it (the default; Shift-click selects) or
// select it (double-click removes). Per machine, as above.
bool              clickSelects();
void              setClickSelects (bool on, bool save = true);

// Changing the key or scale moves the notes along (off: they stay where they
// are, and may be outside it). Per machine.
bool              notesFollowScale();
void              setNotesFollowScale (bool on, bool save = true);

// Resting the mouse on a note explains it (StepExplain.h). Per machine.
bool              explainNotes();
void              setExplainNotes (bool on, bool save = true);

// Font for a role, cached per (role, size, bold). Safe to call from paint:
// returns a reference into a cache that is rebuilt only on setTheme().
const juce::Font& font (Role role, float size, bool bold = false);
// The same, or the small cut of it when `text` would not fit in `width`.
const juce::Font& fontToFit (Role role, float size, bool bold, const juce::String& text, int width);
inline const juce::Font& uiFont (float size, bool bold = false) { return font (Role::Ui, size, bold); }

// Typeface the LookAndFeel should hand out for a default-sans Font.
// nullptr = no override (use JUCE's own default).
juce::Typeface::Ptr typefaceForDefaultSans (bool bold);

// A factory lane colour (one of ensureDrumLanes' defaults) maps to the
// theme's slot; a user-picked colour is returned as stored.
juce::Colour laneColour (juce::uint32 storedArgb, int laneIndex);

// ---- Slop Factory palettes ------------------------------------------------
// The six shared roles of slopfactory-core's palette model. The last theme,
// "Custom", is built from a user palette (Stage by default) that is edited live and saved per
// machine beside the theme choice (ui-custom-palette.txt).
enum class PaletteRole { Desktop, Paper, Ink, Dim, Activity, Selection };
constexpr int kNumPaletteRoles = 6;
const char*  paletteRoleName (PaletteRole);
int          customThemeIndex();
int          stageThemeIndex();     // the default theme
// A 1-bit theme's role colour (Classic returns the Stage palette, so "start
// from" always has something sensible).
juce::Colour paletteColour (int themeIndex, PaletteRole);
// Rebuilds the Custom theme in place and saves it. Callers re-apply the
// theme (GridTheoryEditor::applyTheme) to repaint.
void         setCustomColour (PaletteRole, juce::Colour);
void         copyPaletteToCustom (int fromThemeIndex);

// Optional extras of the Custom palette: a colour per mode (its rail button
// and its notes) and per drum sound (that lane's notes and label). 0 = not
// set: a mode follows ink; a drum sound follows the Drum colour, then ink.
// The drum slots are the default kit's, in ensureDrumLanes() order; a lane
// keeps its slot when moved because the slot rides on its stored colour.
constexpr int kNumModeSlots = 4;    // Mono, Poly, Drum, Arp (the rail order)
constexpr int kNumDrumSlots = 10;   // Kick .. Ride
const char*  modeSlotName (int slot);
const char*  drumSlotName (int slot);
juce::uint32 customModeColour (int slot);
juce::uint32 customDrumColour (int slot);
void         setCustomModeColour (int slot, juce::uint32 argb);   // 0 clears
void         setCustomDrumColour (int slot, juce::uint32 argb);
// Fill every mode and drum slot with Classic's colours (a starting point),
// or clear them all back to ink.
void         setCustomExtrasToClassic();
void         clearCustomExtras();
// WCAG contrast ratio, 1..21 (slopfactory-core asks ink >= 4.5 on paper,
// dim >= 1.6, activity and selection >= 2).
float        contrastRatio (juce::Colour a, juce::Colour b);

// ---- 1-bit helpers (used when theme().oneBit) ------------------------------
// A GEM window title bar across `bar` (paper background, ink line below):
// the title in a tab with a slanted right edge, the rest of the bar filled
// with horizontal rules up to fillRight (pass bar.getRight() for the whole bar).
// Returns the x where the title tab ends.
int drawTitleBar (juce::Graphics& g, juce::Rectangle<int> bar, const juce::String& title,
                  int fillRight);

// Height of a title bar drawn by drawTitleBar.
constexpr int kTitleBarH = 16;

// The ground of a docked panel or strip in a oneBit theme: framed in the pixel
// look, plain in the bold one.
void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour fill);

// Theme colour that reads through to the CURRENT theme every time it is
// used, so file-scope palette constants keep their names in paint code.
struct ThemeColour
{
    juce::Colour Theme::* member;
    operator juce::Colour() const                       { return theme().*member; }
    juce::Colour get() const                            { return theme().*member; }
    juce::Colour withAlpha (float a) const              { return get().withAlpha (a); }
    juce::Colour withMultipliedAlpha (float a) const    { return get().withMultipliedAlpha (a); }
    juce::Colour brighter (float a = 0.4f) const        { return get().brighter (a); }
    juce::Colour darker (float a = 0.4f) const          { return get().darker (a); }
};

} // namespace gridtheory::ui
