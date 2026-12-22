// UISnapshot.cpp
//
// Headless render of the REAL plugin editor to PNG. Builds the processor,
// fills the project with a demo pattern, opens the editor without putting
// it on screen and asks JUCE to rasterise it. Used to compare UI themes
// with actual JUCE output instead of hand-drawn mockups.
//
//   UISnapshot <out.png> <scene> [theme] [scale]
//     scene: poly | mono (every gate length + slides) | voices | drum | mod | arp | settings | gen (GEN + Inspector docks) | pads | padsdrum
//     theme: index into gridtheory::ui::themeName() (default 0)
//     scale: render scale, 1 or 2 (default 2)

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace gridtheory;
// GT_NOTE_GAPS=1 turns on "Mark the silence after short notes".
// GT_STEP_LINES=2..4 draws lines inside steps; GT_SPLIT=1 splits the Act's steps.

namespace
{
    void addNote (Act& a, int step, int pitch, float vel, int len = 1, float prob = 1.0f)
    {
        Note n; n.pitch = pitch; n.velocity = vel; n.lengthSteps = len; n.probability = prob;
        a.steps[(size_t) step].notes.push_back (n);
    }

    void fillPoly (Act& a)
    {
        a.mode = Mode::Poly;
        a.name = "Verse";
        a.scale = Scale::NaturalMinor;
        a.key = 9; // A minor
        a.length = 32;
        a.pageCount = 1;
        // A minor: A3=57 C4=60 E4=64 G4=67 ...
        const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 48, 52, 55 }, { 55, 59, 62 } };
        for (int c = 0; c < 4; ++c)
            for (int t = 0; t < 3; ++t)
                addNote (a, c * 8, chords[c][t], 0.55f + 0.1f * (float) t, 4);
        const int mel[] = { 69, -1, 72, 71, 69, -1, 67, 64, 65, -1, 64, 62, 60, 62, 64, -1,
                            67, -1, 69, 71, 72, -1, 74, 72, 71, -1, 69, 67, 64, 65, 67, -1 };
        for (int s = 0; s < 32; ++s)
            if (mel[s] > 0)
                addNote (a, s, mel[s], 0.45f + 0.5f * (float) ((s * 7) % 5) / 4.0f,
                         1, (s % 11 == 5) ? 0.5f : 1.0f);
        a.steps[6].trig.type = TrigConditionType::Ratio; a.steps[6].trig.ratioN = 1; a.steps[6].trig.ratioM = 2;
        a.steps[13].trig.type = TrigConditionType::Fill;
        a.steps[22].trig.type = TrigConditionType::Percent; a.steps[22].trig.percent = 60.0f;
        a.steps[27].ratchetCount = 3;
    }

    void fillDrum (Act& a)
    {
        a.mode = Mode::Drum;
        a.name = "Groove";
        a.length = 16;
        auto& L = a.drum.lanes;
        auto noteFor = [&] (int lane) { return L[(size_t) lane].midiNote; };
        for (int s = 0; s < 16; ++s)
        {
            if (s % 4 == 0 || s == 10)          addNote (a, s, noteFor (0), s == 10 ? 0.6f : 1.0f);
            if (s % 8 == 4)                     addNote (a, s, noteFor (1), 0.95f);
            if (s == 15)                        addNote (a, s, noteFor (1), 0.4f, 1, 0.5f);
            if (L.size() > 2)                   addNote (a, s, noteFor (2), (s % 2) ? 0.45f : 0.8f);
            if (L.size() > 3 && s % 8 == 6)     addNote (a, s, noteFor (3), 0.7f);
            if (L.size() > 4 && (s == 3 || s == 11 || s == 14)) addNote (a, s, noteFor (4), 0.65f);
            if (L.size() > 6 && s == 7)         addNote (a, s, noteFor (6), 0.8f);
            if (L.size() > 7 && (s == 4 || s == 12)) addNote (a, s, noteFor (7), 0.5f);
        }
        if (L.size() > 4) L[4].length = 12;  // polymetric tom lane
        a.steps[10].trig.type = TrigConditionType::Ratio; a.steps[10].trig.ratioN = 2; a.steps[10].trig.ratioM = 4;
        a.steps[15].trig.type = TrigConditionType::Fill;
        a.steps[7].trig.type  = TrigConditionType::NotFirst;
        a.steps[14].ratchetCount = 2;
    }

    // Every gate length, plus slides, so the short-note look is easy to judge.
    void fillMono (Act& a)
    {
        fillPoly (a);
        a.mode = Mode::Mono;
        const float gates[] = { 0.25f, 0.5f, 0.75f, 1.0f };
        for (int s = 0; s < 32; ++s)
        {
            auto& notes = a.steps[(size_t) s].notes;
            if (notes.size() > 1) notes = { notes.back() };
            for (auto& n : notes)
            {
                n.lengthSteps = 1;
                n.gate = gates[s % 4];
                n.slide = s % 8 == 3;
            }
        }
    }

    void fillArrangement (Project& p)
    {
        // A few populated Acts so the Acts panel and Block strip show content.
        for (int i = 1; i < 6; ++i)
        {
            p.acts[(size_t) i].name = juce::String::charToString ((juce::juce_wchar) ('A' + i));
            addNote (p.acts[(size_t) i], 0, 60, 0.8f);
        }
        auto& b = p.blocks[0];
        const int seq[] = { 0, -1, 1, -1, 0, -1, 2, 3, 0, -1, 1, -1, 4, -1, 5, -2 };
        for (int i = 0; i < 16; ++i) b.cells[(size_t) i].actIndex = seq[i];
        b.cells[6].trig.type = TrigConditionType::Ratio; b.cells[6].trig.ratioN = 1; b.cells[6].trig.ratioM = 2;
        for (int i = 0; i < 8; ++i) p.song.cells[(size_t) i].blockIndex = (i % 3 == 2) ? 1 : (i == 7 ? 2 : 0);
        p.songModeEnabled = true;
        p.blockSequencerEnabled = true;
        p.hasInteracted = true;
    }
}

int main (int argc, char* argv[])
{
    if (argc < 3)
    {
        std::fprintf (stderr, "usage: UISnapshot <out.png> <poly|drum|mod|arp|settings|gen|pads|padsdrum> [theme] [scale]\n");
        return 1;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const juce::String scene (argv[2]);
    int         themeIdx = argc > 3 ? juce::String (argv[3]).getIntValue() : 0;
    const float scale    = argc > 4 ? juce::String (argv[4]).getFloatValue() : 2.0f;

    juce::ScopedJuceInitialiser_GUI juceInit;
    ui::setTheme (themeIdx);
    ui::setShowNoteGaps (std::getenv ("GT_NOTE_GAPS") != nullptr, false);
    if (const char* n = std::getenv ("GT_STEP_LINES")) ui::setStepLines (juce::String (n).getIntValue(), false);

    auto proc = std::make_unique<GridTheoryProcessor>();
    {
        auto& p = proc->getProject();
        fillArrangement (p);
        auto& a = p.acts[0];
        if (scene == "drum" || scene == "padsdrum") { proc->setActMode (0, Mode::Drum); fillDrum (a); p.instanceMode = Mode::Drum; }
        else if (scene == "arp")   { fillPoly (a); a.mode = Mode::Arp; p.instanceMode = Mode::Arp; }
        else if (scene == "mono" || scene == "voices")
        {
            fillMono (a);
            p.instanceMode = Mode::Mono;
            if (scene == "voices")
            {
                a.loops.rhythmLen = 24; a.loops.pitchLen = 5;
                a.canon[0].on = true; a.canon[0].delaySteps = 3; a.canon[0].transpose = 2;
                p.blocks[0].cells[0].pLocks = { { plock_id::degree, 3.0f } };
                p.song.cells[1].pLocks = { { plock_id::degree, 4.0f } };
            }
        }
        else                       { fillPoly (a); p.instanceMode = Mode::Poly; }
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
    {
        gte->setSnapshotMode (proc->getProject().acts[0].mode);
        if (std::getenv ("GT_SPLIT") != nullptr) gte->splitCurrentAct();
        if (scene == "mod") gte->setModPageVisible (true);
        if (scene == "settings") gte->showSettingsForSnapshot (3);
        if (scene == "gen")      gte->showDocksForSnapshot (true, true, false);
        if (scene.startsWith ("pads")) gte->showDocksForSnapshot (false, false, true);
        if (scene == "voices")   gte->showVoicesForSnapshot();
        gte->setSnapshotPlayhead (scene.contains ("drum") ? 6 : 9);
    }
    const bool small = std::getenv ("GT_SMALL") != nullptr;   // the smallest window
    ed->setSize (small ? 820 : 1020, small ? 560 : 700);
    if (scene.startsWith ("pads"))
        if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
            gte->renderPadsForSnapshot();

    // GT_SWITCH_TO=<n>: render once on the start theme, then switch live the
    // way Settings > Display does, to prove the runtime switch leaves no
    // stale colours or cached typefaces behind.
    if (auto* to = std::getenv ("GT_SWITCH_TO"))
        if (auto* gte = dynamic_cast<GridTheoryEditor*> (ed.get()))
        {
            (void) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            ui::setTheme (juce::String (to).getIntValue());
            gte->applyTheme();
            themeIdx = ui::themeIndex();
        }

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, scale);
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (img, os)) { std::fprintf (stderr, "write failed\n"); return 2; }
    std::printf ("wrote %s (%dx%d) theme=%s\n", out.getFullPathName().toRawUTF8(),
                 img.getWidth(), img.getHeight(), ui::themeName (themeIdx));
    ed.reset();
    proc.reset();
    return 0;
}
