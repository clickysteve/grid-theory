// Theme.cpp — theme definitions, typeface loading, font cache.

#include "Theme.h"
#include <BinaryData.h>
#include <map>
#include <cmath>

namespace gridtheory::ui
{

namespace
{
    using C = juce::Colour;

    // ------------------------------------------------------------------
    // Classic: the pre-theme look. Every default in Theme.h IS Classic, so
    // this is just a default-constructed struct.
    // ------------------------------------------------------------------
    Theme makeClassic()
    {
        Theme t;
        t.name = "Classic";
        return t;
    }

    // ------------------------------------------------------------------
    // Slop Factory themes: the 1-bit Atari ST / GEM look shared with The
    // Breakery, ANVIL and DOWNBEAT. A palette is the six shared colour roles
    // of slopfactory-core's palette module (src/palette/model.ts):
    //   desktop   behind the windows
    //   paper     window and panel background
    //   ink       frames, text, notes, stamps, inverted controls
    //   dim       guide lines, tiny labels, empty cells
    //   activity  playheads and now-playing marks
    //   selection selected items (current Act, menu highlight, marquee)
    // Values are copied from core's presets.ts (SHARED_PRESETS, same order).
    // ------------------------------------------------------------------
    struct SlopPalette
    {
        const char* name;
        juce::uint32 desktop, paper, ink, dim, activity, selection;
    };

    // The colour for quiet TEXT (captions, row labels, notes, numbers). The
    // palette's dim is chosen for guide lines and is far too faint to read, so
    // lift it towards ink until it has real contrast on paper.
    C readableDim (C dim, C ink, C paper)
    {
        const float target = juce::jlimit (4.5f, 7.5f, 0.6f * contrastRatio (ink, paper));
        for (int i = 0; i < 20; ++i)
        {
            const auto c = dim.interpolatedWith (ink, (float) i / 20.0f);
            if (contrastRatio (c, paper) >= target) return c;
        }
        return ink;
    }

    bool pixel = false;

    Theme makeSlop (const SlopPalette& p)
    {
        Theme t;
        t.name = p.name;
        const C desk { p.desktop }, paper { p.paper }, ink { p.ink }, dim { p.dim },
                act { p.activity }, sel { p.selection };
        const C quiet = readableDim (dim, ink, paper);

        t.oneBit = true; t.desktop = desk;
        t.windowBg = paper; t.railBg = paper; t.toolbarBg = paper; t.inset = paper;
        t.arrangeBg = paper; t.panelBg = paper; t.cardBg = paper;
        t.divider = ink; t.dividerSoft = dim; t.overlay = desk.withAlpha (0.6f);

        t.control = paper; t.controlBorder = ink; t.controlText = ink;
        t.controlOn = ink; t.controlOnText = paper; t.controlDisabled = paper;
        t.glyph = ink;
        t.menuBg = paper; t.menuText = ink; t.menuOutline = ink;
        t.sliderTrack = ink; t.sliderBg = paper;

        t.text = ink; t.textStrong = ink; t.textMuted = quiet;
        t.textDim = quiet; t.caption = quiet; t.textFaint = quiet;

        t.accent = sel; t.onAccent = paper;
        t.ledOff = paper; t.ledTransport = act; t.ledMidi = act;

        t.gridBg = paper; t.gridAlt = paper; t.gridLine = dim;
        t.beatLine = ink; t.octaveLine = ink;
        t.rowLabel = quiet; t.rowLabelStrong = ink; t.laneName = ink;
        t.shade = dim;
        t.playheadFill = act; t.playheadGlow = act; t.playheadCore = act; t.lanePlayhead = act;

        t.noteMono = ink; t.notePoly = ink; t.noteArp = ink; t.noteChord = ink; t.noteDrum = ink;
        t.noteTail = paper; t.noteInk = paper;
        t.ratchet = ink; t.plock = ink; t.plockRing = paper; t.selection = sel;
        t.tagBg = ink; t.tagText = paper; t.customHueShift = false;
        t.lanes.fill (p.ink);

        t.condRatio = ink; t.condPercent = ink; t.condPrev = ink; t.condNotPrev = ink;
        t.condOnce = ink; t.condFirst = ink; t.condFill = ink; t.condNotFill = ink;
        t.condText = ink; t.condOutlined = true;
        t.condRecurrence = ink; t.chanceLock = sel; t.trigMark = ink;

        t.blockStamp = ink; t.blockStampText = paper;
        t.songStamp  = ink; t.songStampText  = paper;
        t.cellEmpty = dim; t.cellNumber = quiet; t.cellPlayhead = act; t.trigText = ink; t.cellLock = ink;
        t.cellFade = paper.withAlpha (0.75f);
        t.blankCell = paper; t.blankOutline = ink; t.blankGlyph = ink;
        t.chipFill = paper; t.chipOutline = ink; t.chipLabel = ink;
        t.badgeBg = ink; t.badgeText = paper;
        t.actsBg = paper; t.actInUseFill = paper; t.actInUseLine = ink; t.actInUseText = ink;
        t.actCurrent = sel; t.actCurrentText = paper;
        t.arpBarBg = paper; t.chordBarBg = paper;
        t.arpAccent = ink; t.chordAccent = ink; t.bannerText = ink;
        t.variationLine = ink; t.variationText = ink;

        t.controlRadius = 0.0f; t.cellRadius = 0.0f; t.noteRadius = 0.0f; t.panelRadius = 0.0f;
        t.noteStyle = NoteStyle::Block; t.buttonStyle = ButtonStyle::Outline;
        t.dashedEmptyCells = false;

        t.uiFace = Face::Tiny5; t.uiBoldFace = Face::Tiny5;
        // Tiny5 for the small text too: at the same width as Silkscreen its
        // letters are twice as tall. Silkscreen is for the wordmark only.
        t.monoFace = Face::Tiny5; t.captionFace = Face::Tiny5;
        t.displayFace = Face::SilkscreenBold; t.displaySize = 20.0f;
        t.displayUpper = false; t.displayColour = ink; t.displayMark = false;

        if (! pixel)
        {
            t.bold = true;
            t.uiFace = t.uiBoldFace = t.monoFace = t.captionFace = Face::ArchivoBold;
            t.displayFace = Face::ArchivoWide; t.displaySize = 21.0f;
            // Everything around the grid sits on the desktop colour, where the
            // lettering reads on it. Otherwise it is all paper.
            const C ground = contrastRatio (ink, desk) >= 7.0f ? desk : paper;
            t.desktop = ground;
            t.railBg = t.toolbarBg = t.arrangeBg = t.actsBg = t.arpBarBg = t.chordBarBg = ground;
            t.control = t.controlDisabled = t.actInUseFill = t.chipFill = ground;
            t.menuBg = t.panelBg = t.cardBg = paper;
        }
        return t;
    }

    constexpr SlopPalette kSlopPalettes[] = {
        //  name            desktop     paper       ink         dim         activity    selection
        { "Atari",        0xFF000000, 0xFFFFFFFF, 0xFF000000, 0xFF000000, 0xFF000000, 0xFF000000 },
        { "Dark",         0xFF000000, 0xFF17191C, 0xFFD9D4C7, 0xFF8A857A, 0xFFE3B65C, 0xFF7FA7D1 },
        { "Amber",        0xFF0A0500, 0xFF170C00, 0xFFFFB000, 0xFFA86A00, 0xFFFFD884, 0xFFFFB000 },
        { "Green Screen", 0xFF000600, 0xFF031203, 0xFF41FF41, 0xFF1F8F2A, 0xFFC2FFC2, 0xFF41FF41 },
        { "C64",          0xFF7869C4, 0xFF352879, 0xFFB0A8F5, 0xFF7869C4, 0xFFEEEE77, 0xFFB0A8F5 },
        { "Phosphor",     0xFF0C100D, 0xFF1B221D, 0xFF9FB8A4, 0xFF5F7465, 0xFFDBE8C4, 0xFF9FB8A4 },
        { "Pink Noise",   0xFF0B0609, 0xFF170C12, 0xFFFF8CC6, 0xFF9B4F74, 0xFFFFD1E6, 0xFFFF3D9A },
        { "Rave",         0xFF05010A, 0xFF0D0716, 0xFF3FF3FF, 0xFF7A3F9E, 0xFFFF2BD6, 0xFFFF2BD6 },
        { "Paper",        0xFF8C8170, 0xFFF4ECD8, 0xFF2B2622, 0xFF8F846F, 0xFFB8431F, 0xFF2B2622 },
    };

    // Grid Theory's own palette and the DEFAULT theme: white pads on
    // near-black, a green playhead, red selection. Built for contrast and
    // to read like a lit pad controller. Not a slopfactory-core preset.
    constexpr SlopPalette kStagePalette =
        { "Stage",        0xFF000000, 0xFF111111, 0xFFF2F2F2, 0xFF5A5A5A, 0xFF00E05A, 0xFFFF3B5C };
    constexpr size_t kNumSlop   = std::size (kSlopPalettes);
    // Index order (menu order is separate, see SettingsPanel): Classic,
    // the Slop palettes, Stage, Custom. The choice is saved by NAME, so the
    // order can change freely.
    constexpr size_t kNumThemes = 1 + kNumSlop + 2;
    constexpr size_t kStage     = kNumThemes - 2;
    constexpr size_t kCustom    = kNumThemes - 1;

    juce::File customPaletteFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AMFAS").getChildFile ("Grid Theory").getChildFile ("ui-custom-palette.txt");
    }

    constexpr const char* kModeSlotKeys[kNumModeSlots] = { "mono", "poly", "drum", "arp" };
    constexpr const char* kModeSlotNames[kNumModeSlots] = { "Mono", "Poly", "Drum", "Arp" };
    constexpr const char* kDrumSlotKeys[kNumDrumSlots]  = { "kick", "snare", "hh-c", "hh-o", "tom-l",
                                                            "tom-r", "fx", "clap", "crash", "ride" };
    constexpr const char* kDrumSlotNames[kNumDrumSlots] = { "Kick", "Snare", "HH-C", "HH-O", "Tom-L",
                                                            "Tom-R", "FX", "Clap", "Crash", "Ride" };
    // Factory lane colours, slot for slot with ensureDrumLanes() (and
    // Palette.h): what laneColour() recognises as "never customised".
    constexpr juce::uint32 kFactoryLanes[kNumDrumSlots] = { 0xFFE53935, 0xFF43A047, 0xFFFB8C00, 0xFFFDD835,
                                                            0xFF1E3A8A, 0xFF8E24AA, 0xFFE91E63, 0xFFFFFFFF,
                                                            0xFF00BCD4, 0xFF9E9E9E };

    struct CustomStore
    {
        SlopPalette pal = kStagePalette;
        std::array<juce::uint32, kNumModeSlots> mode {};   // 0 = follow ink
        std::array<juce::uint32, kNumDrumSlots> drum {};   // 0 = follow Drum, then ink
    };

    // "key #rrggbb" lines. The six roles come first (older files have only
    // those, and older still were read by position), then any mode / drum
    // slot that is set. Missing or bad lines keep the default.
    CustomStore& customStore()
    {
        static CustomStore s = []
        {
            CustomStore c;
            c.pal.name = "Custom";
            const auto f = customPaletteFile();
            if (! f.existsAsFile()) return c;
            juce::StringArray lines;
            lines.addLines (f.loadFileAsString());
            juce::uint32* roles[] = { &c.pal.desktop, &c.pal.paper, &c.pal.ink, &c.pal.dim,
                                      &c.pal.activity, &c.pal.selection };
            for (int i = 0; i < lines.size(); ++i)
            {
                const auto key = lines[i].upToFirstOccurrenceOf ("#", false, false).trim().toLowerCase();
                const auto hex = lines[i].fromLastOccurrenceOf ("#", false, false).trim();
                if (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdefABCDEF")) continue;
                const auto v = 0xFF000000u | (juce::uint32) hex.getHexValue32();
                juce::uint32* slot = nullptr;
                for (int r = 0; r < kNumPaletteRoles; ++r)
                    if (key == paletteRoleName ((PaletteRole) r)) slot = roles[r];
                for (int m = 0; m < kNumModeSlots; ++m)
                    if (key == kModeSlotKeys[m]) slot = &c.mode[(size_t) m];
                for (int d = 0; d < kNumDrumSlots; ++d)
                    if (key == kDrumSlotKeys[d]) slot = &c.drum[(size_t) d];
                if (slot == nullptr && i < kNumPaletteRoles) slot = roles[i];
                if (slot != nullptr) *slot = v;
            }
            return c;
        }();
        return s;
    }
    SlopPalette& customPalette() { return customStore().pal; }

    // The Custom theme: the six roles, then whichever extras are set.
    Theme makeCustom()
    {
        const auto& s = customStore();
        Theme t = makeSlop (s.pal);
        auto set = [] (juce::Colour& tok, juce::uint32 v) { if (v != 0) tok = C (v); };
        set (t.noteMono, s.mode[0]);
        set (t.notePoly, s.mode[1]);
        set (t.noteDrum, s.mode[2]);
        set (t.noteArp,  s.mode[3]);
        t.noteChord = t.notePoly;   // legacy Chord Acts read as Poly
        for (size_t i = 0; i < (size_t) kNumDrumSlots; ++i)
            t.lanes[i] = s.drum[i] != 0 ? s.drum[i] : s.mode[2] != 0 ? s.mode[2] : s.pal.ink;
        return t;
    }

    std::array<Theme, kNumThemes>& allThemes()
    {
        static std::array<Theme, kNumThemes> themes = []
        {
            std::array<Theme, kNumThemes> a;
            a[0] = makeClassic();
            for (size_t i = 0; i < kNumSlop; ++i)
                a[i + 1] = makeSlop (kSlopPalettes[i]);
            a[kStage]  = makeSlop (kStagePalette);
            a[kCustom] = makeCustom();
            return a;
        }();
        return themes;
    }

    juce::uint32& roleSlot (SlopPalette& p, PaletteRole r)
    {
        switch (r)
        {
            case PaletteRole::Desktop:   return p.desktop;
            case PaletteRole::Paper:     return p.paper;
            case PaletteRole::Ink:       return p.ink;
            case PaletteRole::Dim:       return p.dim;
            case PaletteRole::Activity:  return p.activity;
            case PaletteRole::Selection: break;
        }
        return p.selection;
    }

    void saveCustomPalette()
    {
        auto& s = customStore();
        auto hex = [] (juce::uint32 v) { return juce::String::toHexString ((int) (v & 0xFFFFFFu)).paddedLeft ('0', 6); };
        juce::String text;
        for (int i = 0; i < kNumPaletteRoles; ++i)
        {
            const auto r = (PaletteRole) i;
            text << paletteRoleName (r) << " #" << hex (roleSlot (s.pal, r)) << "\n";
        }
        for (int m = 0; m < kNumModeSlots; ++m)
            if (s.mode[(size_t) m] != 0) text << kModeSlotKeys[m] << " #" << hex (s.mode[(size_t) m]) << "\n";
        for (int d = 0; d < kNumDrumSlots; ++d)
            if (s.drum[(size_t) d] != 0) text << kDrumSlotKeys[d] << " #" << hex (s.drum[(size_t) d]) << "\n";
        const auto f = customPaletteFile();
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }

    int  currentIndex = (int) kStage;   // Stage is the default look
    bool themeChosen  = false;

    bool noteGaps = false;
    int  stepParts = 1;
    bool clickSelect = false, explainOn = true, scaleMoves = false;

    juce::File noteGapsFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AMFAS").getChildFile ("Grid Theory").getChildFile ("ui-note-gaps.txt");
    }

    juce::File lookFile()      { return noteGapsFile().getSiblingFile ("ui-look.txt"); }
    juce::File stepLinesFile() { return noteGapsFile().getSiblingFile ("ui-step-lines.txt"); }
    juce::File clickFile()     { return noteGapsFile().getSiblingFile ("ui-click-note.txt"); }
    juce::File scaleMoveFile() { return noteGapsFile().getSiblingFile ("ui-notes-follow-scale.txt"); }
    juce::File explainFile()   { return noteGapsFile().getSiblingFile ("ui-explain-notes.txt"); }

    void saveText (const juce::File& f, const juce::String& text)
    {
        f.getParentDirectory().createDirectory();
        f.replaceWithText (text);
    }

    juce::File themeSettingsFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("AMFAS").getChildFile ("Grid Theory").getChildFile ("ui-theme.txt");
    }

    // ---- typefaces ---------------------------------------------------
    juce::Typeface::Ptr loadFace (Face f)
    {
        auto make = [] (const char* data, int size)
        {
            return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
        };
        switch (f)
        {
            case Face::Tiny5:                 return make (BinaryData::Tiny5Regular_ttf,                BinaryData::Tiny5Regular_ttfSize);
            case Face::Silkscreen:            return make (BinaryData::SilkscreenRegular_ttf,           BinaryData::SilkscreenRegular_ttfSize);
            case Face::SilkscreenBold:        return make (BinaryData::SilkscreenBold_ttf,              BinaryData::SilkscreenBold_ttfSize);
            case Face::ArchivoBold:           return make (BinaryData::ArchivoBold_ttf,                 BinaryData::ArchivoBold_ttfSize);
            case Face::ArchivoWide:           return make (BinaryData::ArchivoWide_ttf,                 BinaryData::ArchivoWide_ttfSize);
            case Face::System:
            case Face::Impact:                break;
        }
        return {};
    }

    juce::Typeface::Ptr face (Face f)
    {
        static auto& loaded = *new std::map<int, juce::Typeface::Ptr>();   // see fontCache()
        auto it = loaded.find ((int) f);
        if (it != loaded.end()) return it->second;
        auto tf = loadFace (f);
        loaded[(int) f] = tf;
        return tf;
    }

    std::map<int, juce::Font>& fontCache()
    {
        // Never destroyed: a Font torn down by the static destructors at process
        // exit outlives CoreText's own locks and aborts the host as it quits.
        static auto& cache = *new std::map<int, juce::Font>();
        return cache;
    }
}

int         numThemes()            { return (int) allThemes().size(); }
const char* themeName (int index)  { return allThemes()[(size_t) juce::jlimit (0, numThemes() - 1, index)].name; }
const Theme& theme()               { return allThemes()[(size_t) currentIndex]; }
int         themeIndex()           { return currentIndex; }

const char* paletteRoleName (PaletteRole r)
{
    switch (r)
    {
        case PaletteRole::Desktop:   return "desktop";
        case PaletteRole::Paper:     return "paper";
        case PaletteRole::Ink:       return "ink";
        case PaletteRole::Dim:       return "dim";
        case PaletteRole::Activity:  return "activity";
        case PaletteRole::Selection: break;
    }
    return "selection";
}

int customThemeIndex() { return (int) kCustom; }
int stageThemeIndex()  { return (int) kStage; }

juce::Colour paletteColour (int themeIndex, PaletteRole r)
{
    if (themeIndex == (int) kCustom)
        return juce::Colour (roleSlot (customPalette(), r));
    auto p = (themeIndex == (int) kStage || themeIndex <= 0)
                 ? kStagePalette                                        // Classic -> Stage
                 : kSlopPalettes[(size_t) juce::jlimit (1, (int) kNumSlop, themeIndex) - 1];
    return juce::Colour (roleSlot (p, r));
}

void setCustomColour (PaletteRole r, juce::Colour c)
{
    roleSlot (customPalette(), r) = c.withAlpha (1.0f).getARGB();
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

const char* modeSlotName (int slot) { return kModeSlotNames[juce::jlimit (0, kNumModeSlots - 1, slot)]; }
const char* drumSlotName (int slot) { return kDrumSlotNames[juce::jlimit (0, kNumDrumSlots - 1, slot)]; }

juce::uint32 customModeColour (int slot)
{
    return slot >= 0 && slot < kNumModeSlots ? customStore().mode[(size_t) slot] : 0u;
}
juce::uint32 customDrumColour (int slot)
{
    return slot >= 0 && slot < kNumDrumSlots ? customStore().drum[(size_t) slot] : 0u;
}

void setCustomModeColour (int slot, juce::uint32 argb)
{
    if (slot < 0 || slot >= kNumModeSlots) return;
    customStore().mode[(size_t) slot] = argb == 0 ? 0u : (argb | 0xFF000000u);
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

void setCustomDrumColour (int slot, juce::uint32 argb)
{
    if (slot < 0 || slot >= kNumDrumSlots) return;
    customStore().drum[(size_t) slot] = argb == 0 ? 0u : (argb | 0xFF000000u);
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

void setCustomExtrasToClassic()
{
    const Theme classic = makeClassic();
    auto& s = customStore();
    s.mode = { classic.noteMono.getARGB(), classic.notePoly.getARGB(),
               classic.noteDrum.getARGB(), classic.noteArp.getARGB() };
    for (size_t i = 0; i < (size_t) kNumDrumSlots; ++i) s.drum[i] = kFactoryLanes[i];
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

void clearCustomExtras()
{
    auto& s = customStore();
    s.mode.fill (0);
    s.drum.fill (0);
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

void copyPaletteToCustom (int fromThemeIndex)
{
    for (int i = 0; i < kNumPaletteRoles; ++i)
        roleSlot (customPalette(), (PaletteRole) i) = paletteColour (fromThemeIndex, (PaletteRole) i).getARGB();
    allThemes()[kCustom] = makeCustom();
    saveCustomPalette();
}

float contrastRatio (juce::Colour a, juce::Colour b)
{
    auto lum = [] (juce::Colour c)
    {
        auto ch = [] (juce::uint8 v)
        {
            const float x = (float) v / 255.0f;
            return x <= 0.03928f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * ch (c.getRed()) + 0.7152f * ch (c.getGreen()) + 0.0722f * ch (c.getBlue());
    };
    const float la = lum (a), lb = lum (b);
    return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
}

void loadSavedThemeOnce()
{
    if (themeChosen) return;
    themeChosen = true;
    setPixelLook (lookFile().loadFileAsString().trim() == "pixel", false);
    noteGaps = noteGapsFile().loadFileAsString().trim() == "on";
    stepParts = juce::jlimit (1, 4, stepLinesFile().loadFileAsString().getIntValue());
    clickSelect = clickFile().loadFileAsString().trim() == "selects";
    scaleMoves  = scaleMoveFile().loadFileAsString().trim() == "on";
    explainOn   = explainFile().loadFileAsString().trim() != "off";
    const auto f = themeSettingsFile();
    if (! f.existsAsFile()) return;
    const auto name = f.loadFileAsString().trim();
    for (int i = 0; i < numThemes(); ++i)
        if (name == themeName (i)) { setTheme (i); return; }
}

bool pixelLook() { return pixel; }

void setPixelLook (bool on, bool save)
{
    if (on != pixel)
    {
        pixel = on;
        auto& all = allThemes();
        for (size_t i = 0; i < kNumSlop; ++i) all[i + 1] = makeSlop (kSlopPalettes[i]);
        all[kStage]  = makeSlop (kStagePalette);
        all[kCustom] = makeCustom();
        fontCache().clear();
        juce::Typeface::clearTypefaceCache();
    }
    if (save) saveText (lookFile(), on ? "pixel" : "bold");
}

bool showNoteGaps() { return noteGaps; }

void setShowNoteGaps (bool on, bool save)
{
    noteGaps = on;
    if (! save) return;
    const auto f = noteGapsFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (on ? "on" : "off");
}

bool clickSelects() { return clickSelect; }
void setClickSelects (bool on, bool save) { clickSelect = on; if (save) saveText (clickFile(), on ? "selects" : "deletes"); }

bool notesFollowScale() { return scaleMoves; }
void setNotesFollowScale (bool on, bool save) { scaleMoves = on; if (save) saveText (scaleMoveFile(), on ? "on" : "off"); }

bool explainNotes() { return explainOn; }
void setExplainNotes (bool on, bool save) { explainOn = on; if (save) saveText (explainFile(), on ? "on" : "off"); }

int stepLines() { return stepParts; }

void setStepLines (int parts, bool save)
{
    stepParts = juce::jlimit (1, 4, parts);
    if (! save) return;
    const auto f = stepLinesFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (juce::String (stepParts));
}

void saveThemeChoice (int index)
{
    const auto f = themeSettingsFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (themeName (index));
}

void setTheme (int index)
{
    themeChosen = true;
    index = juce::jlimit (0, numThemes() - 1, index);
    if (index == currentIndex && ! fontCache().empty()) return;
    currentIndex = index;
    fontCache().clear();
    // Fonts built from FontOptions(size) resolve their typeface through the
    // default LookAndFeel and cache it; drop that so they pick up the new face.
    juce::Typeface::clearTypefaceCache();
}

juce::Typeface::Ptr typefaceForDefaultSans (bool bold)
{
    const auto& t = theme();
    return face (bold ? t.uiBoldFace : t.uiFace);
}

const juce::Font& font (Role role, float size, bool bold)
{
    const int key = (int) role * 1000000 + (bold ? 100000 : 0) + juce::roundToInt (size * 10.0f);
    auto& cache = fontCache();
    if (auto it = cache.find (key); it != cache.end())
        return it->second;

    const auto& t = theme();
    Face f = Face::System;
    float kerning = 0.0f;
    switch (role)
    {
        case Role::Ui:      f = bold ? t.uiBoldFace : t.uiFace; break;
        case Role::Mono:    f = t.monoFace; break;
        case Role::Caption: f = t.captionFace; kerning = t.captionKerning; break;
        case Role::Display: f = t.displayFace; kerning = t.displayKerning; break;
    }

    // Pixel faces: Tiny5 has one weight (its bold cut fills in and smears),
    // Silkscreen has a real bold, and the size snaps so one font
    // pixel is a whole number of device pixels at 2x (em in steps of 4;
    // both faces are drawn on an 8-per-em grid).
    if (bold && f == Face::Silkscreen) f = Face::SilkscreenBold;
    if (f == Face::Tiny5 || f == Face::Silkscreen || f == Face::SilkscreenBold)
    {
        const bool tiny = f == Face::Tiny5;
        const float ratio = tiny ? 1.125f : 1.28f;
        float em = juce::jmax (12.0f, 4.0f * (float) juce::roundToInt (size / ratio / 4.0f));
        // A Tiny5 capital is only 5/8 of its em, so asking for "14" and
        // getting em 12 looked like a 10px font. em 16 is the reading size;
        // em 12 is only for text that asks for less than 10 (see fontToFit).
        if (tiny)
            em = size < 10.0f ? 12.0f : size < 19.0f ? 16.0f : size < 27.0f ? 24.0f : 32.0f;
        size = em * ratio;
    }
    else if (role != Role::Display)
        size = juce::jmax (size, size < 10.0f ? 10.5f : 12.0f);     // nothing smaller is readable

    juce::FontOptions opts;
    if (f == Face::Impact)
        opts = juce::FontOptions ("Impact", size, juce::Font::plain);
    else if (auto tf = face (f))
        opts = juce::FontOptions (tf).withHeight (size);
    else
        opts = juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
    if (kerning != 0.0f)
        opts = opts.withKerningFactor (kerning);

    return cache.emplace (key, juce::Font (opts)).first->second;
}

const juce::Font& fontToFit (Role role, float size, bool bold, const juce::String& text, int width)
{
    const auto& f = font (role, size, bold);
    if (juce::GlyphArrangement::getStringWidth (f, text) <= (float) width) return f;
    if (theme().bold)       // outlines, not pixels: any size will do
        for (float s = size - 1.0f; s >= 12.0f; s -= 1.0f)
            if (const auto& g = font (role, s, bold); juce::GlyphArrangement::getStringWidth (g, text) <= (float) width) return g;
    return font (role, 9.0f, bold);
}

juce::Colour laneColour (juce::uint32 storedArgb, int laneIndex)
{
    // Factory defaults, in ensureDrumLanes() order. A stored colour equal to
    // one of these was never customised, so it follows the theme.
    const auto& factory = kFactoryLanes;
    const auto& t = theme();
    if (storedArgb == 0)
        return juce::Colour (t.lanes[(size_t) (((laneIndex % 10) + 10) % 10)]);
    for (size_t i = 0; i < std::size (factory); ++i)
        if (factory[i] == storedArgb)
            return juce::Colour (t.lanes[i]);
    return juce::Colour (storedArgb);
}

} // namespace gridtheory::ui

namespace gridtheory::ui
{

void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour fill)
{
    g.setColour (fill);
    g.fillRect (r);
    if (theme().bold) return;
    g.setColour (theme().divider);
    g.drawRect (r, 2);
}

int drawTitleBar (juce::Graphics& g, juce::Rectangle<int> bar, const juce::String& title,
                  int fillRight)
{
    const auto& T = theme();
    const juce::Colour ink = T.text, paper = T.arrangeBg;

    g.setColour (paper);
    g.fillRect (bar);

    const auto& f = font (Role::Ui, 14.0f, true);
    const int textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, title));
    const int tabR  = bar.getX() + 6 + textW + 4;
    constexpr int slantW = 12;

    // Stripe fill behind the tab (GEM's active-window title): every other
    // row, from the slant to fillRight.
    const int stripeL = tabR + slantW / 2;
    if (fillRight > stripeL)
    {
        g.setColour (ink);
        for (int y = bar.getY() + 3; y < bar.getBottom() - 2; y += 2)
            g.fillRect (stripeL, y, fillRight - stripeL, 1);
    }

    // The tab: paper under the title, slanted right edge.
    juce::Path tab;
    tab.startNewSubPath ((float) bar.getX(), (float) bar.getY());
    tab.lineTo ((float) tabR, (float) bar.getY());
    tab.lineTo ((float) (tabR + slantW), (float) bar.getBottom());
    tab.lineTo ((float) bar.getX(), (float) bar.getBottom());
    tab.closeSubPath();
    g.setColour (paper);
    g.fillPath (tab);
    g.setColour (ink);
    g.drawLine ((float) tabR, (float) bar.getY(), (float) (tabR + slantW), (float) bar.getBottom(), 1.0f);

    g.setFont (f);
    g.drawText (title, bar.getX() + 6, bar.getY(), textW + 4, bar.getHeight(),
                juce::Justification::centredLeft, false);

    g.fillRect (bar.getX(), bar.getBottom() - 1, bar.getWidth(), 1);
    return tabR + slantW;
}

} // namespace gridtheory::ui
