// Theme.cpp — theme definitions, typeface loading, font cache.

#include "Theme.h"
#include <BinaryData.h>
#include <map>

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
    // Instrument: warm graphite hardware panel. Bone/cream is the "on"
    // state (inverted keys), so vermilion is free to mean exactly one thing:
    // time is moving (playhead, MIDI LED, wordmark mark). Condensed caps
    // for labels, mono for numbers, square corners, flat notes.
    // ------------------------------------------------------------------
    Theme makeInstrument()
    {
        Theme t;
        t.name = "Instrument";
        const C cream  { 0xFFE9E2D0 }, ink { 0xFF1B1A17 }, signal { 0xFFF2542D };

        t.windowBg = C (0xFF1B1A17); t.railBg = C (0xFF171613); t.toolbarBg = C (0xFF1F1E1A);
        t.inset = C (0xFF141311);    t.arrangeBg = C (0xFF161512); t.panelBg = C (0xFF1F1E1A);
        t.cardBg = C (0xFF1F1E1A);   t.divider = C (0xFF2E2C27);   t.dividerSoft = C (0xFF2A2823);
        t.overlay = C (0xAA0C0B09);

        t.control = C (0xFF2A2823); t.controlBorder = C (0xFF0F0E0C); t.controlText = C (0xFFCFC8B8);
        t.controlOn = cream; t.controlOnText = ink; t.controlDisabled = C (0xFF201F1B);
        t.glyph = C (0xFFCFC8B8);
        t.menuBg = C (0xFF23211D); t.menuText = C (0xFFDDD6C6); t.menuOutline = C (0xFF3A362F);
        t.sliderTrack = C (0xFF8D877A); t.sliderBg = C (0xFF2E2C27);

        t.text = C (0xFFD9D2C2); t.textStrong = C (0xFFEEE8DA); t.textMuted = C (0xFF8D877A);
        t.textDim = C (0xFF6B665B); t.caption = C (0xFF7F796C); t.textFaint = C (0xFF57534A);

        t.accent = signal; t.onAccent = ink;
        t.ledOff = C (0xFF2E2C27); t.ledTransport = C (0xFF9CC77A); t.ledMidi = signal;

        t.gridBg = C (0xFF201F1B); t.gridAlt = C (0xFF1C1B18); t.gridLine = C (0xFF2D2B26);
        t.beatLine = C (0xFF47443C); t.octaveLine = C (0xFF5E5A50);
        t.rowLabel = C (0xFF6B665B); t.rowLabelStrong = C (0xFFB0A999); t.laneName = C (0xFFD9D2C2);
        t.playheadFill = signal.withAlpha (0.08f); t.playheadGlow = signal;
        t.playheadCore = C (0xFFFF8A66); t.lanePlayhead = signal;

        t.noteMono = C (0xFF9CC7BE); t.notePoly = cream; t.noteArp = C (0xFFE8A35C); t.noteChord = C (0xFFB9C98A);
        t.noteTail = C (0xB3201F1B); t.noteInk = ink;
        t.ratchet = C (0xFFE3B66B); t.plock = C (0xFF8FB3C9); t.plockRing = ink; t.selection = C (0xFF8FB3C9);
        t.tagBg = C (0xEE0F0E0C); t.tagText = cream; t.customHueShift = false;
        t.lanes = { 0xFFE0603F, 0xFFD9C9A3, 0xFFD9A441, 0xFFB8B06A, 0xFF6F8FA6,
                    0xFF9C7FA8, 0xFFC4746B, 0xFFEDE6D6, 0xFF7FB0A3, 0xFF8C877C };

        t.condRatio = C (0xFFD9A441); t.condPercent = C (0xFF8FB3C9); t.condPrev = C (0xFF9CC08A);
        t.condNotPrev = C (0xFFD97A66); t.condOnce = C (0xFFB79AC8); t.condFirst = C (0xFF7FB0A3);
        t.condFill = cream; t.condNotFill = C (0xFF8D877A); t.condText = ink; t.condOutlined = true;

        t.blockStamp = C (0xFF2E2B25); t.blockStampText = cream;
        t.songStamp  = C (0xFF2E2B25); t.songStampText  = C (0xFFD9A441);
        t.cellEmpty = C (0xFF2E2C27); t.cellNumber = C (0xFF6B665B); t.cellPlayhead = signal;
        t.trigText = C (0xFF8FB3C9);
        t.blankCell = C (0xFF181714); t.blankOutline = C (0xFF34312B); t.blankGlyph = C (0xFF57534A);
        t.chipFill = C (0xFF23211D); t.chipOutline = C (0xFF34312B); t.chipLabel = C (0xFFB8B1A2);
        t.badgeBg = C (0xFF2E2C27); t.badgeText = C (0xFFD9A441);
        t.actInUseFill = C (0xFF26241F); t.actInUseLine = C (0xFF6B665B); t.actInUseText = C (0xFFD9D2C2);
        t.actCurrent = cream; t.actCurrentText = ink;
        t.arpBarBg = C (0xFF1F1E1A); t.chordBarBg = C (0xFF1F1E1A);
        t.arpAccent = C (0xFFE8A35C); t.chordAccent = cream; t.bannerText = C (0xFFD9C9A3);
        t.variationLine = signal; t.variationText = C (0xFFE8A35C);

        t.controlRadius = 2.0f; t.cellRadius = 1.5f; t.noteRadius = 1.0f; t.panelRadius = 3.0f;
        t.noteStyle = NoteStyle::Flat; t.buttonStyle = ButtonStyle::Key; t.dashedEmptyCells = false;
        t.upperButtons = true;

        t.uiFace = Face::BarlowCondSemiBold; t.uiBoldFace = Face::BarlowCondBold;
        t.monoFace = Face::PlexMonoMedium;   t.captionFace = Face::PlexMonoMedium;
        t.displayFace = Face::BarlowCondBold; t.displaySize = 30.0f;
        t.captionKerning = 0.08f; t.displayKerning = 0.06f; t.displayUpper = true;
        t.displayColour = C (0xFFEEE8DA); t.displayMark = true;
        t.cellFade = t.arrangeBg.withAlpha (0.72f);
        t.actsBg = t.railBg;
        return t;
    }

    // ------------------------------------------------------------------
    // Paper: a light score. Warm paper, ink notes, hairline rules, a red
    // pencil for time and a blue pencil for selection/locks. Notes take
    // velocity as ink density.
    // ------------------------------------------------------------------
    Theme makePaper()
    {
        Theme t;
        t.name = "Paper";
        const C paper { 0xFFF4F1EA }, ink { 0xFF23211D }, red { 0xFFC8412A }, blue { 0xFF2F5D9E };

        t.windowBg = C (0xFFEDE9E0); t.railBg = C (0xFFE5E0D5); t.toolbarBg = C (0xFFE9E4DA);
        t.inset = C (0xFFE4DFD4);    t.arrangeBg = C (0xFFE8E3D9); t.panelBg = C (0xFFF2EEE6);
        t.cardBg = C (0xFFF2EEE6);   t.divider = C (0xFFCFC8BA);   t.dividerSoft = C (0xFFD8D2C5);
        t.overlay = C (0x66302A20);

        t.control = C (0xFFEDE9E0); t.controlBorder = C (0xFFB3AB9B); t.controlText = C (0xFF2A2723);
        t.controlOn = ink; t.controlOnText = paper; t.controlDisabled = C (0xFFE6E1D6);
        t.glyph = C (0xFF2A2723);
        t.menuBg = C (0xFFF6F3EC); t.menuText = ink; t.menuOutline = C (0xFFB3AB9B);
        t.sliderTrack = ink; t.sliderBg = C (0xFFD8D2C5);

        t.text = C (0xFF2A2723); t.textStrong = C (0xFF141311); t.textMuted = C (0xFF7A7368);
        t.textDim = C (0xFF9A9285); t.caption = C (0xFF8A8275); t.textFaint = C (0xFFADA597);

        t.accent = red; t.onAccent = paper;
        t.ledOff = C (0xFFD8D2C5); t.ledTransport = C (0xFF3E8A4F); t.ledMidi = red;

        t.gridBg = paper; t.gridAlt = C (0xFFEEEAE2); t.gridLine = C (0xFFDDD7CA);
        t.beatLine = C (0xFFBDB5A5); t.octaveLine = C (0xFF9C9384);
        t.rowLabel = C (0xFF9A9285); t.rowLabelStrong = C (0xFF3A3631); t.laneName = C (0xFF2A2723);
        t.shade = C (0xFFB5AC99);
        t.playheadFill = red.withAlpha (0.07f); t.playheadGlow = red;
        t.playheadCore = red; t.lanePlayhead = red;

        t.noteMono = blue; t.notePoly = ink; t.noteArp = C (0xFFB5522C); t.noteChord = C (0xFF4F7A3A);
        t.noteTail = C (0xA6F4F1EA); t.noteInk = paper;
        t.ratchet = C (0xFFB5522C); t.plock = blue; t.plockRing = paper; t.selection = blue;
        t.tagBg = ink; t.tagText = paper; t.customHueShift = false;
        t.lanes = { 0xFF23211D, 0xFFC8412A, 0xFF2F5D9E, 0xFF6E8FBF, 0xFF7A6A4F,
                    0xFF8A6F94, 0xFFB5522C, 0xFF5A554C, 0xFF4F7A3A, 0xFF9A9285 };

        t.condRatio = C (0xFFB5522C); t.condPercent = blue; t.condPrev = C (0xFF4F7A3A);
        t.condNotPrev = red; t.condOnce = C (0xFF7A5A8F); t.condFirst = C (0xFF3F7F78);
        t.condFill = ink; t.condNotFill = C (0xFF9A9285); t.condText = paper; t.condOutlined = true;

        t.blockStamp = ink; t.blockStampText = paper;
        t.songStamp  = C (0xFFDAD3C5); t.songStampText = ink;
        t.cellEmpty = C (0xFFCFC8BA); t.cellNumber = C (0xFF9A9285); t.cellPlayhead = red;
        t.trigText = blue;
        t.blankCell = C (0xFFE4DFD4); t.blankOutline = C (0xFFCFC8BA); t.blankGlyph = C (0xFFADA597);
        t.chipFill = paper; t.chipOutline = C (0xFFCFC8BA); t.chipLabel = C (0xFF3A3631);
        t.badgeBg = C (0xFFE4DFD4); t.badgeText = blue;
        t.actInUseFill = paper; t.actInUseLine = C (0xFF7A7368); t.actInUseText = ink;
        t.actCurrent = ink; t.actCurrentText = paper;
        t.arpBarBg = C (0xFFE9E4DA); t.chordBarBg = C (0xFFE9E4DA);
        t.arpAccent = C (0xFFB5522C); t.chordAccent = ink; t.bannerText = C (0xFF3A3631);
        t.variationLine = red; t.variationText = red;

        t.controlRadius = 2.0f; t.cellRadius = 1.0f; t.noteRadius = 1.0f; t.panelRadius = 2.0f;
        t.noteStyle = NoteStyle::Flat; t.buttonStyle = ButtonStyle::Outline; t.dashedEmptyCells = false;

        t.uiFace = Face::PlexSansCondMedium; t.uiBoldFace = Face::PlexSansCondSemiBold;
        t.monoFace = Face::PlexMono;         t.captionFace = Face::PlexMonoMedium;
        t.displayFace = Face::InstrumentSerifItalic; t.displaySize = 36.0f;
        t.captionKerning = 0.06f; t.displayKerning = 0.0f; t.displayUpper = false;
        t.displayColour = C (0xFF141311); t.displayMark = false;
        t.cellFade = t.arrangeBg.withAlpha (0.72f);
        t.actsBg = t.railBg;
        return t;
    }

    // ------------------------------------------------------------------
    // Phosphor: one hue. Amber on black, everything a brightness step of
    // the same colour; distinctions carried by labels, outlines and
    // brightness instead of a rainbow. Mono type, zero radius.
    // ------------------------------------------------------------------
    Theme makePhosphor()
    {
        Theme t;
        t.name = "Phosphor";
        const C amber { 0xFFFFB000 }, black { 0xFF0E0B06 }, hot { 0xFFFFD166 };

        t.windowBg = black; t.railBg = C (0xFF0B0905); t.toolbarBg = C (0xFF110D07);
        t.inset = C (0xFF0A0804); t.arrangeBg = C (0xFF0C0A05); t.panelBg = C (0xFF120E07);
        t.cardBg = C (0xFF120E07); t.divider = C (0xFF3B2A07); t.dividerSoft = C (0xFF2B1F06);
        t.overlay = C (0xCC000000);

        t.control = C (0xFF120E07); t.controlBorder = C (0xFF6E4C00); t.controlText = C (0xFFE8A200);
        t.controlOn = amber; t.controlOnText = black; t.controlDisabled = black;
        t.glyph = C (0xFFE8A200);
        t.menuBg = C (0xFF120E07); t.menuText = amber; t.menuOutline = C (0xFF6E4C00);
        t.sliderTrack = C (0xFFB87E00); t.sliderBg = C (0xFF2B1F06);

        t.text = C (0xFFE8A200); t.textStrong = C (0xFFFFC233); t.textMuted = C (0xFF9C6C00);
        t.textDim = C (0xFF6E4C00); t.caption = C (0xFF8A6000); t.textFaint = C (0xFF503800);

        t.accent = amber; t.onAccent = black;
        t.ledOff = C (0xFF2B1F06); t.ledTransport = amber; t.ledMidi = hot;

        t.gridBg = C (0xFF110D07); t.gridAlt = black; t.gridLine = C (0xFF2B1F06);
        t.beatLine = C (0xFF4A3508); t.octaveLine = C (0xFF6E4C00);
        t.rowLabel = C (0xFF6E4C00); t.rowLabelStrong = C (0xFFE8A200); t.laneName = C (0xFFE8A200);
        t.playheadFill = amber.withAlpha (0.10f); t.playheadGlow = amber;
        t.playheadCore = C (0xFFFFE08A); t.lanePlayhead = hot;

        t.noteMono = amber; t.notePoly = amber; t.noteArp = amber; t.noteChord = amber;
        t.noteTail = C (0xCC0E0B06); t.noteInk = black;
        t.ratchet = hot; t.plock = hot; t.plockRing = black; t.selection = C (0xFFFFE08A);
        t.tagBg = C (0xFF000000); t.tagText = amber; t.customHueShift = false;
        t.lanes = { 0xFFFFB000, 0xFFFFC94D, 0xFFE09A00, 0xFFFFD98A, 0xFFB87E00,
                    0xFFFFE6B3, 0xFF9C6C00, 0xFFFFF0CC, 0xFFD68F00, 0xFF7A5400 };

        t.condRatio = amber; t.condPercent = C (0xFFFFC94D); t.condPrev = C (0xFFE09A00);
        t.condNotPrev = C (0xFFFF8A00); t.condOnce = C (0xFFFFD98A); t.condFirst = C (0xFFD68F00);
        t.condFill = C (0xFFFFF0CC); t.condNotFill = C (0xFF9C6C00); t.condText = black;
        t.condOutlined = true;

        t.blockStamp = amber; t.blockStampText = amber;
        t.songStamp  = hot;   t.songStampText  = hot; t.stampsOutlined = true;
        t.cellEmpty = C (0xFF3B2A07); t.cellNumber = C (0xFF6E4C00); t.cellPlayhead = C (0xFFFFF0CC);
        t.trigText = hot;
        t.blankCell = C (0xFF0B0905); t.blankOutline = C (0xFF3B2A07); t.blankGlyph = C (0xFF503800);
        t.chipFill = C (0xFF110D07); t.chipOutline = C (0xFF5C4210); t.chipLabel = C (0xFFE8A200);
        t.badgeBg = C (0xFF2B1F06); t.badgeText = hot;
        t.actInUseFill = C (0xFF140F07); t.actInUseLine = C (0xFF9C6C00); t.actInUseText = amber;
        t.actCurrent = amber; t.actCurrentText = black;
        t.arpBarBg = C (0xFF110D07); t.chordBarBg = C (0xFF110D07);
        t.arpAccent = amber; t.chordAccent = amber; t.bannerText = C (0xFFFFC94D);
        t.variationLine = amber; t.variationText = hot;

        t.controlRadius = 0.0f; t.cellRadius = 0.0f; t.noteRadius = 0.0f; t.panelRadius = 0.0f;
        t.noteStyle = NoteStyle::Outline; t.buttonStyle = ButtonStyle::Outline; t.dashedEmptyCells = true;

        t.uiFace = Face::DMMono; t.uiBoldFace = Face::DMMonoMedium;
        t.monoFace = Face::DMMonoMedium; t.captionFace = Face::DMMono;
        t.displayFace = Face::VT323; t.displaySize = 34.0f;
        t.captionKerning = 0.1f; t.displayKerning = 0.04f; t.displayUpper = true;
        t.displayColour = amber; t.displayMark = false;
        t.cellFade = t.arrangeBg.withAlpha (0.72f);
        t.actsBg = t.railBg;
        return t;
    }

    // ------------------------------------------------------------------
    // Studio: the conservative step. Keeps dark + colour coding, but on a
    // cool blue-black with a calm, equal-lightness palette, tonal (not
    // saturated) active states and one mint accent.
    // ------------------------------------------------------------------
    Theme makeStudio()
    {
        Theme t;
        t.name = "Studio";
        const C mint { 0xFF7DD3C0 }, ink { 0xFF0F1114 };

        t.windowBg = C (0xFF14161A); t.railBg = C (0xFF101215); t.toolbarBg = C (0xFF171A1F);
        t.inset = C (0xFF0F1114);    t.arrangeBg = C (0xFF121418); t.panelBg = C (0xFF1A1D22);
        t.cardBg = C (0xFF181B20);   t.divider = C (0xFF252A31);   t.dividerSoft = C (0xFF20242A);

        t.control = C (0xFF1D2127); t.controlBorder = C (0xFF2B3038); t.controlText = C (0xFFC5CBD3);
        t.controlOn = C (0xFF18332F); t.controlOnText = mint; t.controlDisabled = C (0xFF171A1F);
        t.glyph = C (0xFFC5CBD3);
        t.menuBg = C (0xFF1A1D22); t.menuText = C (0xFFD5DAE1); t.menuOutline = C (0xFF2B3038);
        t.sliderTrack = C (0xFF4A535E); t.sliderBg = C (0xFF252A31);

        t.text = C (0xFFD5DAE1); t.textStrong = C (0xFFEEF1F5); t.textMuted = C (0xFF7D8692);
        t.textDim = C (0xFF5B636E); t.caption = C (0xFF66707C); t.textFaint = C (0xFF474E58);

        t.accent = mint; t.onAccent = ink;
        t.ledOff = C (0xFF252A31); t.ledTransport = mint; t.ledMidi = C (0xFFF0B35A);

        t.gridBg = C (0xFF181B20); t.gridAlt = C (0xFF16191D); t.gridLine = C (0xFF23272E);
        t.beatLine = C (0xFF333A43); t.octaveLine = C (0xFF4A535E);
        t.rowLabel = C (0xFF5B636E); t.rowLabelStrong = C (0xFFAEB6C1); t.laneName = C (0xFFD5DAE1);
        t.playheadFill = mint.withAlpha (0.07f); t.playheadGlow = mint;
        t.playheadCore = C (0xFFB5F0E3); t.lanePlayhead = mint;

        t.noteMono = C (0xFF7FC4E8); t.notePoly = C (0xFFE8C77F); t.noteArp = C (0xFFE89A7F);
        t.noteChord = C (0xFF9FD49A);
        t.noteTail = C (0xB3181B20); t.noteInk = ink;
        t.ratchet = C (0xFFE8C77F); t.plock = C (0xFF7FC4E8); t.plockRing = ink; t.selection = C (0xFF7FC4E8);
        t.tagBg = C (0xEE0F1114); t.tagText = C (0xFFEEF1F5); t.customHueShift = false;
        t.lanes = { 0xFFE8857A, 0xFF9FD49A, 0xFFE8B07A, 0xFFE8D57F, 0xFF7FA8E8,
                    0xFFB59AE8, 0xFFE88AB8, 0xFFDCE1E8, 0xFF7FD4D8, 0xFF9AA3AE };

        t.condRatio = C (0xFFE8B07A); t.condPercent = C (0xFF7FA8E8); t.condPrev = C (0xFF9FD49A);
        t.condNotPrev = C (0xFFE8857A); t.condOnce = C (0xFFB59AE8); t.condFirst = C (0xFF7FD4D8);
        t.condFill = C (0xFFE8D57F); t.condNotFill = C (0xFF9AA3AE); t.condText = ink;

        t.blockStamp = C (0xFF243341); t.blockStampText = C (0xFFB9D7F0);
        t.songStamp  = C (0xFF213A31); t.songStampText  = C (0xFFA9DDB0);
        t.cellEmpty = C (0xFF252A31); t.cellNumber = C (0xFF5B636E); t.cellPlayhead = mint;
        t.trigText = C (0xFF7FA8E8);
        t.blankCell = C (0xFF121418); t.blankOutline = C (0xFF2B3038); t.blankGlyph = C (0xFF474E58);
        t.chipFill = C (0xFF1D2127); t.chipOutline = C (0xFF2B3038); t.chipLabel = C (0xFFAEB6C1);
        t.badgeBg = C (0xFF1F3540); t.badgeText = C (0xFF7FC4E8);
        t.actInUseFill = C (0xFF1D2127); t.actInUseLine = C (0xFF4A535E); t.actInUseText = C (0xFFD5DAE1);
        t.actCurrent = mint; t.actCurrentText = ink;
        t.arpBarBg = C (0xFF171A1F); t.chordBarBg = C (0xFF171A1F);
        t.arpAccent = C (0xFFE89A7F); t.chordAccent = C (0xFFE8C77F); t.bannerText = C (0xFFE8C77F);
        t.variationLine = mint; t.variationText = C (0xFFB5F0E3);

        t.controlRadius = 4.0f; t.cellRadius = 3.0f; t.noteRadius = 2.5f; t.panelRadius = 6.0f;
        t.noteStyle = NoteStyle::Flat; t.buttonStyle = ButtonStyle::Tonal; t.dashedEmptyCells = false;

        t.uiFace = Face::PlexSansCondMedium; t.uiBoldFace = Face::PlexSansCondSemiBold;
        t.monoFace = Face::DMMono;           t.captionFace = Face::DMMonoMedium;
        t.displayFace = Face::PlexSansCondSemiBold; t.displaySize = 22.0f;
        t.captionKerning = 0.08f; t.displayKerning = 0.14f; t.displayUpper = true;
        t.displayColour = C (0xFFEEF1F5); t.displayMark = true;
        return t;
    }

    // ------------------------------------------------------------------
    // Atari: the Slop Factory 1-bit look (Atari ST / GEM). Black ink on white
    // paper, panels as framed windows on a black desktop, greys only as
    // dither patterns, selection by inversion, pixel type (Tiny5 for the
    // interface, Silkscreen for numbers and captions). Velocity reads as fill
    // density, the playhead as a 25% dither column.
    // ------------------------------------------------------------------
    Theme makeAtari()
    {
        Theme t;
        t.name = "Atari";
        const C ink { 0xFF000000 }, paper { 0xFFFFFFFF };

        t.oneBit = true; t.desktop = ink;
        t.windowBg = paper; t.railBg = paper; t.toolbarBg = paper; t.inset = paper;
        t.arrangeBg = paper; t.panelBg = paper; t.cardBg = paper;
        t.divider = ink; t.dividerSoft = ink; t.overlay = C (0x66000000);

        t.control = paper; t.controlBorder = ink; t.controlText = ink;
        t.controlOn = ink; t.controlOnText = paper; t.controlDisabled = paper;
        t.glyph = ink;
        t.menuBg = paper; t.menuText = ink; t.menuOutline = ink;
        t.sliderTrack = ink; t.sliderBg = paper;

        t.text = ink; t.textStrong = ink; t.textMuted = ink;
        t.textDim = ink; t.caption = ink; t.textFaint = ink;

        t.accent = ink; t.onAccent = paper;
        t.ledOff = paper; t.ledTransport = ink; t.ledMidi = ink;

        t.gridBg = paper; t.gridAlt = paper; t.gridLine = ink;
        t.beatLine = ink; t.octaveLine = ink;
        t.rowLabel = ink; t.rowLabelStrong = ink; t.laneName = ink;
        t.shade = ink;
        t.playheadFill = ink; t.playheadGlow = ink; t.playheadCore = ink; t.lanePlayhead = ink;

        t.noteMono = ink; t.notePoly = ink; t.noteArp = ink; t.noteChord = ink;
        t.noteTail = paper; t.noteInk = paper;
        t.ratchet = ink; t.plock = ink; t.plockRing = paper; t.selection = ink;
        t.tagBg = ink; t.tagText = paper; t.customHueShift = false;
        t.lanes.fill (0xFF000000);

        t.condRatio = ink; t.condPercent = ink; t.condPrev = ink; t.condNotPrev = ink;
        t.condOnce = ink; t.condFirst = ink; t.condFill = ink; t.condNotFill = ink;
        t.condText = ink; t.condOutlined = true;

        t.blockStamp = ink; t.blockStampText = paper;
        t.songStamp  = ink; t.songStampText  = paper;
        t.cellEmpty = ink; t.cellNumber = ink; t.cellPlayhead = ink; t.trigText = ink;
        t.cellFade = paper.withAlpha (0.75f);
        t.blankCell = paper; t.blankOutline = ink; t.blankGlyph = ink;
        t.chipFill = paper; t.chipOutline = ink; t.chipLabel = ink;
        t.badgeBg = ink; t.badgeText = paper;
        t.actsBg = paper; t.actInUseFill = paper; t.actInUseLine = ink; t.actInUseText = ink;
        t.actCurrent = ink; t.actCurrentText = paper;
        t.arpBarBg = paper; t.chordBarBg = paper;
        t.arpAccent = ink; t.chordAccent = ink; t.bannerText = ink;
        t.variationLine = ink; t.variationText = ink;

        t.controlRadius = 0.0f; t.cellRadius = 0.0f; t.noteRadius = 0.0f; t.panelRadius = 0.0f;
        t.noteStyle = NoteStyle::Dither; t.buttonStyle = ButtonStyle::Outline;
        t.dashedEmptyCells = true;

        t.uiFace = Face::Tiny5; t.uiBoldFace = Face::Tiny5Bold;
        t.monoFace = Face::Silkscreen; t.captionFace = Face::Silkscreen;
        t.displayFace = Face::SilkscreenBold; t.displaySize = 20.0f;
        t.captionKerning = 0.0f; t.displayKerning = 0.0f; t.displayUpper = false;
        t.displayColour = ink; t.displayMark = false;
        return t;
    }

    const std::array<Theme, 6>& allThemes()
    {
        static const std::array<Theme, 6> themes { makeClassic(), makeInstrument(), makePaper(),
                                                   makePhosphor(), makeStudio(), makeAtari() };
        return themes;
    }

    int  currentIndex = 0;
    bool themeChosen  = false;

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
            case Face::BarlowCondSemiBold:    return make (BinaryData::BarlowCondensedSemiBold_ttf,     BinaryData::BarlowCondensedSemiBold_ttfSize);
            case Face::BarlowCondBold:        return make (BinaryData::BarlowCondensedBold_ttf,         BinaryData::BarlowCondensedBold_ttfSize);
            case Face::PlexMono:              return make (BinaryData::IBMPlexMonoRegular_ttf,          BinaryData::IBMPlexMonoRegular_ttfSize);
            case Face::PlexMonoMedium:        return make (BinaryData::IBMPlexMonoMedium_ttf,           BinaryData::IBMPlexMonoMedium_ttfSize);
            case Face::PlexMonoSemiBold:      return make (BinaryData::IBMPlexMonoSemiBold_ttf,         BinaryData::IBMPlexMonoSemiBold_ttfSize);
            case Face::PlexSansCondMedium:    return make (BinaryData::IBMPlexSansCondensedMedium_ttf,  BinaryData::IBMPlexSansCondensedMedium_ttfSize);
            case Face::PlexSansCondSemiBold:  return make (BinaryData::IBMPlexSansCondensedSemiBold_ttf,BinaryData::IBMPlexSansCondensedSemiBold_ttfSize);
            case Face::DMMono:                return make (BinaryData::DMMonoRegular_ttf,               BinaryData::DMMonoRegular_ttfSize);
            case Face::DMMonoMedium:          return make (BinaryData::DMMonoMedium_ttf,                BinaryData::DMMonoMedium_ttfSize);
            case Face::VT323:                 return make (BinaryData::VT323Regular_ttf,                BinaryData::VT323Regular_ttfSize);
            case Face::InstrumentSerif:       return make (BinaryData::InstrumentSerifRegular_ttf,      BinaryData::InstrumentSerifRegular_ttfSize);
            case Face::InstrumentSerifItalic: return make (BinaryData::InstrumentSerifItalic_ttf,       BinaryData::InstrumentSerifItalic_ttfSize);
            case Face::Tiny5:                 return make (BinaryData::Tiny5Regular_ttf,                BinaryData::Tiny5Regular_ttfSize);
            case Face::Tiny5Bold:             return make (BinaryData::Tiny5Bold_ttf,                   BinaryData::Tiny5Bold_ttfSize);
            case Face::Silkscreen:            return make (BinaryData::SilkscreenRegular_ttf,           BinaryData::SilkscreenRegular_ttfSize);
            case Face::SilkscreenBold:        return make (BinaryData::SilkscreenBold_ttf,              BinaryData::SilkscreenBold_ttfSize);
            case Face::System:
            case Face::Impact:                break;
        }
        return {};
    }

    juce::Typeface::Ptr face (Face f)
    {
        static std::map<int, juce::Typeface::Ptr> loaded;
        auto it = loaded.find ((int) f);
        if (it != loaded.end()) return it->second;
        auto tf = loadFace (f);
        loaded[(int) f] = tf;
        return tf;
    }

    std::map<int, juce::Font>& fontCache()
    {
        static std::map<int, juce::Font> cache;
        return cache;
    }
}

int         numThemes()            { return (int) allThemes().size(); }
const char* themeName (int index)  { return allThemes()[(size_t) juce::jlimit (0, numThemes() - 1, index)].name; }
const Theme& theme()               { return allThemes()[(size_t) currentIndex]; }
int         themeIndex()           { return currentIndex; }

void loadSavedThemeOnce()
{
    if (themeChosen) return;
    themeChosen = true;
    const auto f = themeSettingsFile();
    if (! f.existsAsFile()) return;
    const auto name = f.loadFileAsString().trim();
    for (int i = 0; i < numThemes(); ++i)
        if (name == themeName (i)) { setTheme (i); return; }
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

    // Pixel faces: bold picks the bold cut, and the size snaps so one font
    // pixel is a whole number of device pixels at 2x (em in steps of 4;
    // both faces are drawn on an 8-per-em grid).
    if (bold && f == Face::Silkscreen) f = Face::SilkscreenBold;
    if (bold && f == Face::Tiny5)      f = Face::Tiny5Bold;
    if (f == Face::Tiny5 || f == Face::Tiny5Bold || f == Face::Silkscreen || f == Face::SilkscreenBold)
    {
        const float ratio = (f == Face::Tiny5 || f == Face::Tiny5Bold) ? 1.125f : 1.28f;
        const float em = juce::jmax (8.0f, 4.0f * (float) juce::roundToInt (size / ratio / 4.0f));
        size = em * ratio;
    }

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

juce::Colour laneColour (juce::uint32 storedArgb, int laneIndex)
{
    // Factory defaults, in ensureDrumLanes() order. A stored colour equal to
    // one of these was never customised, so it follows the theme.
    static constexpr juce::uint32 factory[] = { 0xFFE53935, 0xFF43A047, 0xFFFB8C00, 0xFFFDD835,
                                                0xFF1E3A8A, 0xFF8E24AA, 0xFFE91E63, 0xFFFFFFFF,
                                                0xFF00BCD4, 0xFF9E9E9E };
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

namespace
{
    // 4x4 tiles; '#' = ink.
    const char* ditherRows (Dither d)
    {
        switch (d)
        {
            case Dither::Grey:      return "#.#..#.##.#..#.#";
            case Dither::LightGrey: return "#.....#.#.....#.";
            case Dither::Dots:      return ".....#..........";
            case Dither::Hatch:     return "...#..#..#..#...";
        }
        return "................";
    }

    const juce::Image& ditherTile (Dither d, juce::Colour ink)
    {
        static std::map<std::pair<int, juce::uint32>, juce::Image> tiles;
        const auto key = std::make_pair ((int) d, ink.getARGB());
        if (auto it = tiles.find (key); it != tiles.end())
            return it->second;

        juce::Image img (juce::Image::ARGB, 4, 4, true);
        const char* rows = ditherRows (d);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
                if (rows[y * 4 + x] == '#')
                    img.setPixelAt (x, y, ink);
        return tiles.emplace (key, img).first->second;
    }
}

void fillDither (juce::Graphics& g, juce::Rectangle<float> r, Dither d, juce::Colour ink)
{
    if (r.isEmpty()) return;
    juce::Graphics::ScopedSaveState save (g);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.setFillType (juce::FillType (ditherTile (d, ink), juce::AffineTransform()));
    g.fillRect (r);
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
