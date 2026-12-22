// SongTools.cpp

#include "SongTools.h"

namespace gridtheory
{

const char* const kSongShapeNames[kNumSongShapes] =
    { "Build and drop", "Slow rise", "Verse and chorus", "Strip it down" };

namespace
{
    enum : int { kKick = 1, kSnare = 2, kHats = 4, kRest = 8 };          // drums by role

    struct Section
    {
        int   units;                // of the whole song's length
        int   energy, energyEnd;    // 0..100; different = a build, in steps
        int   without;              // drums left out
        int   octave = 0;
        float gate = 0.0f;          // 0 = as written
    };

    std::vector<Section> shapeOf (int shape)
    {
        switch (shape)
        {
            case 1:  return { { 2, 10, 25, kKick | kSnare | kRest }, { 2, 30, 45, kSnare | kRest }, { 2, 50, 60, kRest },
                              { 4, 65, 85, 0 }, { 1, 25, 10, kKick | kSnare } };
            case 2:  return { { 1, 25, 25, kKick | kSnare }, { 2, 45, 45, kRest }, { 2, 75, 75, 0 }, { 2, 45, 45, kRest },
                              { 2, 75, 75, 0 }, { 1, 20, 20, kKick | kHats, 0, 0.4f }, { 2, 85, 85, 0 }, { 1, 25, 25, kKick | kSnare } };
            case 3:  return { { 2, 80, 80, 0 }, { 2, 60, 60, kRest }, { 2, 45, 45, kSnare | kRest }, { 2, 25, 25, kKick | kSnare },
                              { 1, 15, 15, kKick | kSnare | kRest } };
            default: return { { 1, 20, 20, kKick | kSnare }, { 2, 30, 60, kKick }, { 2, 85, 85, 0 }, { 1, 20, 20, kKick | kSnare | kRest, 0, 0.4f },
                              { 1, 40, 70, kKick, 0, 0.5f }, { 2, 90, 90, 0 }, { 1, 25, 15, kSnare | kRest } };
        }
    }

    int roleOf (const DrumLane& l)
    {
        switch (l.midiNote)
        {
            case 35: case 36:                            return kKick;
            case 37: case 38: case 39: case 40:          return kSnare;
            case 42: case 44: case 46: case 51: case 59: return kHats;
            default: break;
        }
        const auto n = l.name.toLowerCase();
        return n.contains ("kick") || n == "bd" ? kKick : n.contains ("snare") || n.contains ("clap") ? kSnare
             : n.contains ("hat") || n.startsWith ("hh") || n.contains ("ride") ? kHats : kRest;
    }
}

int growSong (Project& p, int block, int openAct, int shape, int bars, juce::uint32 seed, double barPpq)
{
    block = juce::jlimit (0, 15, block);
    auto& b = p.blocks[(size_t) block];
    bool any = false;
    for (int i = 0; i < juce::jlimit (1, 64, b.length); ++i) any = any || b.cells[(size_t) i].actIndex >= 0;
    if (! any) { b = Block(); b.length = 1; b.cells[0].actIndex = juce::jlimit (0, 15, openAct); }

    const Act* drums = nullptr;
    for (int i = 0; i < juce::jlimit (1, 64, b.length) && drums == nullptr; ++i)
        if (const int a = b.cells[(size_t) i].actIndex; a >= 0 && p.acts[(size_t) a].mode == Mode::Drum) drums = &p.acts[(size_t) a];

    juce::Random r ((juce::int64) seed);
    const auto sections = shapeOf (shape);
    int units = 0;
    for (const auto& s : sections) units += s.units;
    // Sections last whole rounds of the Block, or it would never get past its
    // first cells.
    const int round = juce::jmax (1, (int) std::ceil (blockPassArrivals (b, block) * blockCellPpq (b, barPpq) / barPpq - 1.0e-6));
    const int unit  = juce::jlimit (1, 64, juce::jmax (1, juce::roundToInt ((double) bars / units / round)) * round);

    auto& song = p.song;
    for (auto& c : song.cells) c = SongCell();
    song.energy.fill (50);
    song.energyOn = song.energySteps = true;
    song.transportMode = TransportMode::Forward;

    int cell = 0, total = 0;
    for (const auto& s : sections)
    {
        // Which drum role stays out can change from one roll to the next.
        int without = s.without;
        if (seed != 0 && without != 0 && r.nextInt (3) == 0) without ^= 1 << r.nextInt (4);
        if (without == (kKick | kSnare | kHats | kRest)) without ^= kHats;
        const int shift = seed == 0 ? 0 : r.nextInt (21) - 10;
        const float gate = s.gate > 0.0f ? s.gate : 0.0f;
        const bool  up   = seed != 0 && s.gate > 0.0f && r.nextBool();

        // A build climbs in up to four steps.
        const int length = unit * s.units;
        int parts = s.energy != s.energyEnd ? juce::jmin (4, length / round) : 1;
        while (length % (parts * round) != 0) --parts;
        for (int k = 0; k < parts && cell < 64; ++k, ++cell)
        {
            auto& c = song.cells[(size_t) cell];
            c.blockIndex   = block;
            c.explicitBars = length / parts;
            const float x  = parts > 1 ? (float) k / (float) (parts - 1) : 0.0f;
            song.energy[(size_t) cell] = (juce::int8) juce::jlimit (5, 100, juce::roundToInt (s.energy + (s.energyEnd - s.energy) * x) + shift);
            if (drums != nullptr)
            {
                int mask = 0;
                // The last steps of a build bring the drums back one by one.
                const int out = parts > 2 && k >= parts - 1 ? without & (without - 1) : without;
                for (int i = 0; i < juce::jmin (16, (int) drums->drum.lanes.size()); ++i)
                    if ((roleOf (drums->drum.lanes[(size_t) i]) & out) != 0) mask |= 1 << i;
                if (mask != 0) c.pLocks.push_back ({ plock_id::lanesOff, (float) mask });
            }
            if (gate > 0.0f) c.pLocks.push_back ({ plock_id::gate, gate });
            if (up)          c.pLocks.push_back ({ plock_id::octave, 1.0f });
            total += length / parts;
        }
    }
    song.length    = cell;
    song.loopStart = 0;
    song.loopEnd   = cell - 1;
    song.pageCount = juce::jmax (1, (cell + 15) / 16);
    p.songModeEnabled = p.blockSequencerEnabled = true;
    return total;
}

int songFromBars (Project& p, const Sequencer::PlayedBar* bars, int count)
{
    // A Block that plays one Act (or silence) a bar at a time and nothing else.
    auto blockFor = [&p] (int act) -> int
    {
        const int want = act >= 0 ? act : kBlockCellBlank;
        int empty = -1;
        for (int i = 0; i < 16; ++i)
        {
            const auto& b = p.blocks[(size_t) i];
            const auto& c = b.cells[0];
            bool none = true;
            for (const auto& x : b.cells) none = none && x.actIndex == kBlockCellEmpty;
            if (none && empty < 0) empty = i;
            if (b.length == 1 && b.seqRateDivision == 1 && ! b.freeze && c.actIndex == want && c.pLocks.empty()
                && c.trig.type == TrigConditionType::None && ! c.retriggerOverride.has_value() && ! followActive (c.follow)) return i;
        }
        if (empty < 0) return -1;
        auto& b = p.blocks[(size_t) empty];
        const auto name = b.name;
        b = Block();
        b.name = name;
        b.length = 1;
        b.seqRateDivision = 1;
        b.cells[0].actIndex = want;
        return empty;
    };
    const bool scenes = ! (p.scenes[0] == Scene() && p.scenes[1] == Scene());
    auto fader = [scenes] (const Sequencer::PlayedBar& b) { return scenes ? juce::roundToInt (b.scene * 20.0f) : 0; };

    auto& song = p.song;
    std::array<SongCell, 64> cells;
    int cell = 0, used = 0;
    while (used < count && cell < 64)
    {
        const auto& first = bars[used];
        int n = 1;
        while (used + n < count && n < 256 && bars[used + n].act == first.act && bars[used + n].lanesOff == first.lanesOff
               && fader (bars[used + n]) == fader (first)) ++n;
        const int block = blockFor (first.act);
        if (block < 0) break;
        auto& c = cells[(size_t) cell++];
        c.blockIndex   = block;
        c.explicitBars = n;
        if (first.lanesOff != 0) c.pLocks.push_back ({ plock_id::lanesOff, (float) first.lanesOff });
        if (scenes)              c.pLocks.push_back ({ plock_id::scene, (float) fader (first) / 20.0f });
        // The mutes are in the Song now.
        if (first.act >= 0)
            for (auto& l : p.acts[(size_t) first.act].drum.lanes) l.muted = l.soloed = l.muteQueued = false;
        used += n;
    }
    if (used == 0) return 0;
    song.cells     = cells;
    song.length    = cell;
    song.loopStart = 0;
    song.loopEnd   = cell - 1;
    song.pageCount = juce::jmax (1, (cell + 15) / 16);
    song.energyOn  = false;
    song.transportMode = TransportMode::Forward;
    p.songModeEnabled = p.blockSequencerEnabled = true;
    return used;
}

} // namespace gridtheory
