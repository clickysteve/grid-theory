// Progression.cpp

#include "Progression.h"
#include <algorithm>
#include <numeric>

namespace gridtheory
{

namespace
{
    int mod12 (int v) { return ((v % 12) + 12) % 12; }

    bool isMinorish (Scale s)
    {
        bool third3 = false, third4 = false;
        const auto d = scaleDefinition (s);
        for (int i = 0; i < d.count; ++i) { third3 |= d.steps[i] == 3; third4 |= d.steps[i] == 4; }
        return third3 && ! third4;
    }

    constexpr int kMajorSteps[7] = { 0, 2, 4, 5, 7, 9, 11 };

    // --- Reading ---------------------------------------------------------

    struct Reader
    {
        juce::String s;
        bool take (const char* what)
        {
            const auto w = juce::String::fromUTF8 (what);
            if (! s.startsWith (w)) return false;
            s = s.substring (w.length());
            return true;
        }
        int takeAccidentals()
        {
            int n = 0;
            for (;;)
            {
                if (take ("#")) ++n;
                else if (take ("b")) --n;
                else return n;
            }
        }
    };

    // Everything after the root. False = not understood.
    bool readQuality (Reader& r, bool lowerNumeral, std::vector<int>& tones)
    {
        int third = lowerNumeral ? 3 : 4, fifth = 7, seventh = 0;
        bool major7 = false, dim = false, sixth = false;
        std::vector<int> extra, drop;
        auto extend = [&] (int upTo)
        {
            seventh = major7 ? 11 : dim ? 9 : 10;
            if (upTo >= 9)  extra.push_back (14);
            if (upTo >= 11) extra.push_back (17);
            if (upTo >= 13) extra.push_back (21);
        };
        auto alter = [&] (int from, int to) { drop.push_back (from); extra.push_back (to); };

        while (r.s.isNotEmpty())
        {
            if (r.take ("(") || r.take (")") || r.take (",")) continue;
            if (r.take ("maj") || r.take ("Maj") || r.take ("MAJ") || r.take ("M") || r.take ("^") || r.take ("\xce\x94"))
            { major7 = true; if (r.s.isEmpty()) break; continue; }
            if (r.take ("mM7") || r.take ("mmaj7")) { third = 3; major7 = true; extend (7); continue; }
            if (r.take ("min") || r.take ("mi") || r.take ("m") || r.take ("-")) { third = 3; continue; }
            if (r.take ("dim") || r.take ("o") || r.take ("\xc2\xb0")) { third = 3; fifth = 6; dim = true; continue; }
            if (r.take ("\xc3\xb8") || r.take ("h")) { third = 3; fifth = 6; seventh = 10; r.take ("7"); continue; }
            if (r.take ("aug") || r.take ("+")) { fifth = 8; continue; }
            if (r.take ("sus2")) { third = 2; continue; }
            if (r.take ("sus4") || r.take ("sus")) { third = 5; continue; }
            if (r.take ("add9") || r.take ("add2"))   { extra.push_back (14); continue; }
            if (r.take ("add11") || r.take ("add4"))  { extra.push_back (17); continue; }
            if (r.take ("add13") || r.take ("add6"))  { sixth = true; continue; }
            if (r.take ("no3")) { third = 0; continue; }
            if (r.take ("no5")) { fifth = 0; continue; }
            if (r.take ("6/9") || r.take ("69")) { sixth = true; extra.push_back (14); continue; }
            if (r.take ("alt")) { extend (7); fifth = 8; extra.push_back (13); continue; }
            if (r.take ("b5"))  { fifth = 6; continue; }
            if (r.take ("#5") || r.take ("b13")) { fifth = 8; continue; }
            if (r.take ("b9"))  { alter (14, 13); if (seventh == 0) extend (7); continue; }
            if (r.take ("#9"))  { alter (14, 15); if (seventh == 0) extend (7); continue; }
            if (r.take ("#11")) { alter (17, 18); continue; }
            if (r.take ("13")) { extend (13); continue; }
            if (r.take ("11")) { extend (11); continue; }
            if (r.take ("9"))  { extend (9); continue; }
            if (r.take ("7"))  { extend (7); continue; }
            if (r.take ("6"))  { sixth = true; continue; }
            if (r.take ("5"))  { third = 0; continue; }
            return false;
        }
        tones = { 0 };
        if (third > 0) tones.push_back (third);
        if (fifth > 0) tones.push_back (fifth);
        if (sixth) tones.push_back (9);
        if (seventh > 0) tones.push_back (seventh);
        for (int e : extra)
            if (std::find (drop.begin(), drop.end(), e) == drop.end()) tones.push_back (e);
        std::sort (tones.begin(), tones.end());
        tones.erase (std::unique (tones.begin(), tones.end()), tones.end());
        return tones.size() >= 2;
    }

    // "VII", "iv": 0-based degree, or -1. Longest first.
    int readNumeral (Reader& r, bool& lower)
    {
        static const char* up[]  = { "VII", "III", "VI", "IV", "II", "V", "I" };
        static const char* low[] = { "vii", "iii", "vi", "iv", "ii", "v", "i" };
        static const int   deg[] = { 6, 2, 5, 3, 1, 4, 0 };
        for (int i = 0; i < 7; ++i)
        {
            if (r.take (up[i]))  { lower = false; return deg[i]; }
            if (r.take (low[i])) { lower = true;  return deg[i]; }
        }
        return -1;
    }

    int readLetter (Reader& r)
    {
        static const int pcs[] = { 9, 11, 0, 2, 4, 5, 7 };   // A..G
        if (r.s.isEmpty()) return -1;
        const auto c = juce::CharacterFunctions::toUpperCase (r.s[0]);
        if (c < 'A' || c > 'G') return -1;
        r.s = r.s.substring (1);
        return mod12 (pcs[(int) (c - 'A')] + r.takeAccidentals());
    }

    struct Numeral { bool is = false, plain = false, lower = false; int degree = 0; };

    // One chord. Numerals give their root relative to `key`.
    bool readChord (const juce::String& word, int key, Scale scale, ChordSymbol& out, Numeral& num)
    {
        // A numeral first: "bVII" is one, "Bb" and "b" are not.
        {
            Reader r { word };
            const int acc = r.takeAccidentals();
            const int deg = readNumeral (r, num.lower);
            if (deg >= 0)
            {
                num.is = true; num.plain = acc == 0; num.degree = deg;
                const auto def = scaleDefinition (scale);
                const int* steps = def.count == 7 ? def.steps
                                 : isMinorish (scale) ? scaleDefinition (Scale::NaturalMinor).steps : kMajorSteps;
                out.root = mod12 (key + (acc == 0 ? steps[deg] : kMajorSteps[deg] + acc));
                auto body = r.s;
                const int slash = body.lastIndexOfChar ('/');
                if (slash >= 0 && ! body.substring (slash).startsWith ("/9"))
                {
                    Reader b { body.substring (slash + 1) };
                    const int bacc = b.takeAccidentals();
                    bool l = false;
                    const int bd = readNumeral (b, l);
                    if (bd < 0 || b.s.isNotEmpty()) return false;
                    // V/ii is the V of ii; any other slash is a bass note.
                    if (deg == 4 || deg == 6)
                    {
                        const int target = key + (bacc == 0 ? steps[bd] : kMajorSteps[bd] + bacc);
                        out.root = mod12 (target + (deg == 4 ? 7 : -1));
                        Reader q { body.substring (0, slash) };
                        num.plain = false;
                        return readQuality (q, num.lower, out.tones);
                    }
                    out.bass = mod12 (key + (bacc == 0 ? steps[bd] : kMajorSteps[bd] + bacc));
                    body = body.substring (0, slash);
                }
                Reader q { body };
                return readQuality (q, num.lower, out.tones);
            }
        }
        Reader r { word };
        out.root = readLetter (r);
        if (out.root < 0) return false;
        auto body = r.s;
        const int slash = body.lastIndexOfChar ('/');
        if (slash >= 0 && ! body.substring (slash).startsWith ("/9"))
        {
            Reader b { body.substring (slash + 1) };
            out.bass = readLetter (b);
            if (out.bass < 0 || b.s.isNotEmpty()) return false;
            body = body.substring (0, slash);
        }
        Reader q { body };
        return readQuality (q, false, out.tones);
    }

    // P, L and R on a major or minor triad.
    bool transform (ChordSymbol& c, juce::juce_wchar move)
    {
        const bool minor = std::find (c.tones.begin(), c.tones.end(), 3) != c.tones.end();
        const bool major = std::find (c.tones.begin(), c.tones.end(), 4) != c.tones.end();
        if (minor == major) return false;
        if (move == 'L')      c.root = mod12 (c.root + (major ? 4 : -4));
        else if (move == 'R') c.root = mod12 (c.root + (major ? -3 : 3));
        c.tones = major ? std::vector<int> { 0, 3, 7 } : std::vector<int> { 0, 4, 7 };
        c.bass = -1;
        return true;
    }

    // The key the chords are most at home in. Keeps the one given on a tie.
    void findKey (TypedProgression& p, int key, Scale scale)
    {
        auto misses = [&p] (int k, Scale s)
        {
            const int mask = scaleMask (s);
            int n = 0;
            for (const auto& c : p.chords)
                for (int t : c.chord.tones) n += ((mask >> mod12 (c.chord.root + t - k)) & 1) != 0 ? 0 : 1;
            return n;
        };
        p.key = key; p.scale = scale;
        const int here = misses (key, scale);
        if (here == 0) return;
        auto score = [&] (int k, Scale s)
        {
            const bool minor = isMinorish (s);
            auto home = [&] (const ChordSymbol& c)
            {
                const bool cm = std::find (c.tones.begin(), c.tones.end(), 3) != c.tones.end();
                return c.root == k && cm == minor;
            };
            return 4 * misses (k, s) - (home (p.chords.front().chord) ? 3 : 0) - (home (p.chords.back().chord) ? 1 : 0);
        };
        int best = 4 * here;
        for (const auto s : { Scale::Major, Scale::NaturalMinor })
            for (int k = 0; k < 12; ++k)
                if (const int sc = score (k, s); sc < best) { best = sc; p.key = k; p.scale = s; }
    }

    // --- Naming ----------------------------------------------------------

    struct Shape { int mask; const char* text; };

    constexpr int bits() { return 0; }
    template <typename... Rest> constexpr int bits (int a, Rest... rest) { return (1 << a) | bits (rest...); }

    const Shape kShapes[] = {
        { bits (0, 4, 7),        "" },       { bits (0, 3, 7),        "m" },
        { bits (0, 3, 6),        "dim" },    { bits (0, 4, 8),        "aug" },
        { bits (0, 2, 7),        "sus2" },   { bits (0, 5, 7),        "sus4" },
        { bits (0, 7),           "5" },      { bits (0, 4),           "" },
        { bits (0, 3),           "m" },
        { bits (0, 4, 7, 10),    "7" },      { bits (0, 4, 7, 11),    "maj7" },
        { bits (0, 3, 7, 10),    "m7" },     { bits (0, 3, 7, 11),    "mM7" },
        { bits (0, 3, 6, 9),     "dim7" },   { bits (0, 3, 6, 10),    "m7b5" },
        { bits (0, 4, 8, 10),    "aug7" },   { bits (0, 4, 8, 11),    "maj7#5" },
        { bits (0, 4, 6, 10),    "7b5" },    { bits (0, 5, 7, 10),    "7sus4" },
        { bits (0, 2, 7, 10),    "7sus2" },
        { bits (0, 5, 7, 11),    "maj7sus4" }, { bits (0, 2, 7, 11),  "maj7sus2" },
        { bits (0, 4, 10),       "7" },      { bits (0, 4, 11),       "maj7" },
        { bits (0, 3, 10),       "m7" },
        { bits (0, 4, 7, 9),     "6" },      { bits (0, 3, 7, 9),     "m6" },
        { bits (0, 2, 4, 7),     "add9" },   { bits (0, 2, 3, 7),     "madd9" },
        { bits (0, 4, 5, 7),     "add11" },  { bits (0, 3, 5, 7),     "madd11" },
        { bits (0, 2, 4, 7, 9),  "69" },     { bits (0, 2, 3, 7, 9),  "m69" },
        { bits (0, 2, 4, 7, 10), "9" },      { bits (0, 2, 4, 7, 11), "maj9" },
        { bits (0, 2, 3, 7, 10), "m9" },     { bits (0, 2, 3, 7, 11), "mM9" },
        { bits (0, 2, 5, 7, 10), "9sus4" },
        { bits (0, 1, 4, 7, 10), "7b9" },    { bits (0, 3, 4, 7, 10), "7#9" },
        { bits (0, 1, 3, 7, 10), "m7b9" },   { bits (0, 1, 3, 6, 10), "m7b5b9" },
        { bits (0, 1, 4, 8, 10), "7alt" },
        { bits (0, 4, 6, 7, 11), "maj7#11" }, { bits (0, 4, 6, 7, 10), "7#11" },
        { bits (0, 2, 4, 5, 7, 10), "11" },  { bits (0, 2, 3, 5, 7, 10), "m11" },
        { bits (0, 2, 4, 5, 7, 9, 10), "13" }, { bits (0, 2, 4, 7, 9, 10), "13no11" },
    };

    const char* shapeFor (int mask)
    {
        for (const auto& s : kShapes) if (s.mask == mask) return s.text;
        return nullptr;
    }

    int pcMask (const std::vector<int>& pitches, int root)
    {
        int m = 0;
        for (int p : pitches) m |= 1 << mod12 (p - root);
        return m;
    }

    int distance (const std::vector<int>& a, const std::vector<int>& b)
    {
        auto one = [] (const std::vector<int>& from, const std::vector<int>& to)
        {
            int t = 0;
            for (int p : from)
            {
                int d = 1000;
                for (int q : to) d = juce::jmin (d, std::abs (p - q));
                t += d;
            }
            return t;
        };
        return one (a, b) + one (b, a);
    }

    Note chordNote (int pitch, int steps)
    {
        Note n;
        n.pitch = juce::jlimit (0, 127, pitch);
        n.velocity = 0.78f;
        n.gate = 0.98f;
        n.lengthSteps = juce::jmax (1, steps);
        return n;
    }
}

// ===========================================================================

TypedProgression readProgression (const juce::String& typed, int key, Scale scale)
{
    TypedProgression out;
    out.key = juce::jlimit (0, 11, key);
    out.scale = scale;

    auto text = typed.replace (juce::String::fromUTF8 ("\xe2\x99\xad"), "b")
                     .replace (juce::String::fromUTF8 ("\xe2\x99\xaf"), "#")
                     .replace (juce::String::fromUTF8 ("\xe2\x80\x93"), " ")
                     .replaceCharacters (";\n\t", "   ");
    // Commas and dashes between chords are spaces; "C-7" is C minor 7.
    juce::String clean;
    for (int i = 0; i < text.length(); ++i)
    {
        const auto c = text[i];
        const auto next = i + 1 < text.length() ? text[i + 1] : (juce::juce_wchar) ' ';
        const bool chordNext = (next >= 'A' && next <= 'G') || next == 'I' || next == 'V' || next == 'i' || next == 'v';
        const bool alone = i == 0 || text[i - 1] == ' ';
        const bool gap = (c == '-' && (chordNext || (alone && next == ' '))) || (c == ',' && (chordNext || next == ' '));
        clean << (gap ? juce::String (" ") : juce::String::charToString (c));
    }

    std::vector<juce::StringArray> bars;
    if (clean.containsChar ('|'))
    {
        auto pieces = juce::StringArray::fromTokens (clean, "|", {});
        for (const auto& b : pieces)
            if (b.trim().isNotEmpty()) bars.push_back (juce::StringArray::fromTokens (b.trim(), " ", {}));
    }
    else
        for (const auto& w : juce::StringArray::fromTokens (clean, " ", {}))
            if (w.isNotEmpty()) bars.push_back ({ w });

    // Numerals: "i" alone means the key is minor, "I" that it is major.
    {
        bool lowerOne = false, upperOne = false;
        for (const auto& b : bars)
            for (const auto& w : b)
            {
                Reader r { w };
                bool low = false;
                if (readNumeral (r, low) == 0) (low ? lowerOne : upperOne) = true;
            }
        if (lowerOne != upperOne)
        {
            if (lowerOne && ! isMinorish (scale)) out.scale = Scale::NaturalMinor;
            if (upperOne &&   isMinorish (scale)) out.scale = Scale::Major;
        }
    }

    int letters = 0;
    for (size_t b = 0; b < bars.size(); ++b)
    {
        auto words = bars[b];
        words.removeEmptyStrings();
        const double each = 1.0 / (double) juce::jmax (1, words.size());
        for (int i = 0; i < words.size(); ++i)
        {
            const auto w = words[i];
            const double at = (double) b + i * each;
            if (w == "." || w == "%" || w == "/")
            {
                if (out.chords.empty()) { out.error = "Start with a chord"; return out; }
                out.chords.back().length += each;
                continue;
            }
            TypedChord t;
            t.start = at; t.length = each;
            if (w.containsOnly ("PLR"))
            {
                if (out.chords.empty()) { out.error = "Start with a chord, then P, L or R"; return out; }
                t.chord = out.chords.back().chord;
                for (int k = 0; k < w.length(); ++k)
                    if (! transform (t.chord, w[k])) { out.error = "P, L and R need a major or minor chord before them"; return out; }
            }
            else
            {
                Numeral num;
                if (! readChord (w, out.key, out.scale, t.chord, num)) { out.error = "\"" + w + "\" is not a chord I know"; return out; }
                if (num.is) out.numerals = true; else ++letters;
            }
            out.chords.push_back (std::move (t));
        }
    }
    out.bars = (double) bars.size();
    if (out.chords.empty()) { out.error = "Type some chords, like Am F C G"; return out; }
    if (letters > 0) findKey (out, out.key, out.scale);
    return out;
}

bool usesFlats (int key, Scale scale)
{
    const int relativeMajor = mod12 (key + (isMinorish (scale) ? 3 : 0));
    // G D A E B F#: sharps. The others, C with its borrowed chords too: flats.
    for (int k : { 7, 2, 9, 4, 11, 6 }) if (relativeMajor == k) return false;
    return true;
}

juce::String noteName (int pc, bool flats)
{
    static const char* sharp[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* flat[]  = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return (flats ? flat : sharp)[mod12 (pc)];
}

juce::String nameChord (const std::vector<int>& pitches, bool flats)
{
    if (pitches.empty()) return {};
    const int low = mod12 (*std::min_element (pitches.begin(), pitches.end()));
    std::array<bool, 12> pcs {};
    int kinds = 0;
    for (int p : pitches) if (! pcs[(size_t) mod12 (p)]) { pcs[(size_t) mod12 (p)] = true; ++kinds; }
    if (kinds == 1) return noteName (low, flats);

    // A bass note of its own (doubled above, or well apart from the rest) is
    // written after a slash; an inversion in close position is just the chord.
    auto sorted = pitches;
    std::sort (sorted.begin(), sorted.end());
    sorted.erase (std::unique (sorted.begin(), sorted.end()), sorted.end());
    const std::vector<int> upper (sorted.begin() + 1, sorted.end());
    bool ownBass = ! upper.empty() && upper.front() - sorted.front() >= 7;
    for (int p : upper) ownBass = ownBass || mod12 (p) == low;
    auto under = [&] (int r) { return ownBass && r != low ? "/" + noteName (low, flats) : juce::String(); };

    if (const char* s = shapeFor (pcMask (pitches, low))) return noteName (low, flats) + s;
    std::vector<int> roots { chordRootOf (pcs, low) };
    for (int k = 1; k < 12; ++k) if (pcs[(size_t) mod12 (low + k)]) roots.push_back (mod12 (low + k));
    if (ownBass)
        for (int r : roots)
            if (const char* s = shapeFor (pcMask (upper, r)); s != nullptr && upper.size() > 1) return noteName (r, flats) + s + under (r);
    for (int r : roots)
        if (const char* s = shapeFor (pcMask (pitches, r))) return noteName (r, flats) + s + under (r);

    // No name: the biggest named chord in it, with a + for the rest.
    const int root = roots[0], mask = pcMask (pitches, root);
    const Shape* best = nullptr;
    auto size = [] (int m) { int n = 0; for (; m != 0; m &= m - 1) ++n; return n; };
    for (const auto& s : kShapes)
        if ((s.mask & mask) == s.mask && (best == nullptr || size (s.mask) > size (best->mask))) best = &s;
    return noteName (root, flats) + (best != nullptr ? best->text : "") + "+" + under (root);
}

int chordStarts (const Act& act, std::array<int, 64>& steps)
{
    int count = 0, mask = -1, low = -1;
    const int len = actLength (act);
    for (int s = 0; s < len; ++s)
    {
        const auto& notes = act.steps[(size_t) s].notes;
        if (notes.empty()) continue;
        int m = 0, lowest = 1000;
        for (const auto& n : notes) { m |= 1 << mod12 (n.pitch); lowest = juce::jmin (lowest, n.pitch); }
        if (m == mask && mod12 (lowest) == low) continue;
        mask = m; low = mod12 (lowest);
        steps[(size_t) count++] = s;
    }
    return count;
}

std::vector<ActChord> chordsIn (const Act& act)
{
    std::array<int, 64> at {};
    const int count = chordStarts (act, at);
    std::vector<ActChord> out;
    for (int i = 0; i < count; ++i)
    {
        ActChord c;
        c.step  = at[(size_t) i];
        c.steps = (i + 1 < count ? at[(size_t) i + 1] : actLength (act)) - c.step;
        for (const auto& n : act.steps[(size_t) c.step].notes) c.pitches.push_back (n.pitch);
        std::sort (c.pitches.begin(), c.pitches.end());
        c.pitches.erase (std::unique (c.pitches.begin(), c.pitches.end()), c.pitches.end());
        out.push_back (std::move (c));
    }
    return out;
}

int chordIndexAt (const Act& act, double ppq)
{
    std::array<int, 64> starts {};
    const int count = chordStarts (act, starts), at = chordTrackStep (act, ppq);
    int found = count - 1;                     // before the first one, the last still holds
    for (int i = 0; i < count; ++i) if (starts[(size_t) i] <= at) found = i;
    return found;
}

juce::uint64 packNotes (const std::vector<int>& p)
{
    juce::uint64 v = kNoNotes;
    for (size_t i = 0; i < p.size() && i < 8; ++i)
        v = (v & ~((juce::uint64) 0xFF << (8 * i))) | ((juce::uint64) juce::jlimit (0, 127, p[i]) << (8 * i));
    return v;
}

juce::uint64 packStep (const GridStep& s)
{
    juce::uint64 v = kNoNotes;
    for (size_t i = 0; i < s.notes.size() && i < 8; ++i)
        v = (v & ~((juce::uint64) 0xFF << (8 * i))) | ((juce::uint64) juce::jlimit (0, 127, s.notes[i].pitch) << (8 * i));
    return v;
}

std::vector<int> unpackNotes (juce::uint64 v)
{
    std::vector<int> out;
    for (int i = 0; i < 8; ++i)
        if (const int n = (int) ((v >> (8 * i)) & 0xFF); n < 128) out.push_back (n);
    std::sort (out.begin(), out.end());
    return out;
}

bool putChord (Act& a, int slot, const std::vector<int>& pitches, double barPpq)
{
    if (pitches.empty()) return false;
    const auto list = chordsIn (a);
    if (slot >= 0 && slot < (int) list.size()) { replaceChord (a, list[(size_t) slot], pitches); return true; }
    if (! list.empty()) return appendChord (a, pitches);
    TypedProgression one;
    one.chords.push_back ({ { mod12 (pitches.front()), -1, { 0, 4, 7 } }, 0.0, 1.0 });
    one.bars = 1.0; one.key = a.key; one.scale = a.scale;
    if (! writeProgression (a, one, barPpq)) return false;
    replaceChord (a, chordsIn (a).front(), pitches);
    return true;
}

bool isEmptyAct (const Act& a)
{
    for (const auto& s : a.steps) if (! s.notes.empty()) return false;
    return true;
}

// Also nothing put away in its Poly pattern, which the chords would replace.
static bool isFree (const Act& a)
{
    if (a.mode != Mode::Poly)
        for (const auto& s : a.modeStash[(size_t) Mode::Poly]) if (! s.notes.empty()) return false;
    return isEmptyAct (a);
}

int chordHome (const Project& p, int openAct)
{
    const int n = (int) p.acts.size();
    if (p.chordTrackAct >= 0 && p.chordTrackAct < n) return p.chordTrackAct;
    if (p.acts[(size_t) openAct].mode == Mode::Poly && isEmptyAct (p.acts[(size_t) openAct])) return openAct;
    for (int i = 1; i < n; ++i)
        if (isFree (p.acts[(size_t) ((openAct + i) % n)])) return (openAct + i) % n;
    return -1;
}

juce::String progressionText (const Act& act, double barPpq)
{
    const auto chords = chordsIn (act);
    if (chords.empty()) return {};
    const bool flats = usesFlats (act.key, act.scale);
    const double perBar = juce::jmax (1.0, barPpq * act.seqRateDivision / 4.0);     // steps
    const int bars = juce::jmax (1, (int) std::ceil (actLength (act) / perBar - 1.0e-6));

    // Which chord plays at a moment; before the first it is the last one.
    auto at = [&] (double step)
    {
        int found = -1;
        for (int i = 0; i < (int) chords.size(); ++i) if (chords[(size_t) i].step <= step + 1.0e-6) found = i;
        return found < 0 ? (int) chords.size() - 1 : found;
    };
    juce::StringArray out;
    bool split = false;
    int before = -1;
    for (int b = 0; b < bars; ++b)
    {
        // The fewest equal parts that catch every change in the bar.
        int parts = 1;
        for (int n : { 1, 2, 3, 4, 6, 8, 12, 16 })
        {
            parts = n;
            bool all = true;
            for (const auto& c : chords)
            {
                const double in = (c.step - b * perBar) / perBar;
                if (in > 1.0e-6 && in < 1.0 - 1.0e-6) all = all && std::abs (in * n - std::round (in * n)) < 1.0e-6;
            }
            if (all) break;
        }
        split = split || parts > 1;
        juce::StringArray bar;
        for (int i = 0; i < parts; ++i)
        {
            const int c = at ((b + (double) i / parts) * perBar);
            bar.add (c == before ? juce::String (".") : nameChord (chords[(size_t) c].pitches, flats));
            before = c;
        }
        out.add (bar.joinIntoString (" "));
    }
    return out.joinIntoString (split ? " | " : " ");
}

std::vector<int> nearestVoicing (const std::vector<int>& chord, const std::vector<int>& prev)
{
    auto best = chord;
    if (prev.empty() || chord.size() < 2) return best;
    const auto name = nameChord (chord, true);
    int bestCost = distance (chord, prev);
    auto cand = chord;
    for (int& n : cand) n -= 24;
    for (int i = 0; i < (int) chord.size() * 4; ++i)
    {
        // The next inversion up.
        std::rotate (cand.begin(), cand.begin() + 1, cand.end());
        while (cand.back() <= cand[cand.size() - 2]) cand.back() += 12;
        if (cand.front() < 48 || cand.back() > 84) continue;
        const int d = distance (cand, prev);
        // Some turned round are another chord (Am7 with C below is C6).
        if (d < bestCost && nameChord (cand, true) == name) { bestCost = d; best = cand; }
    }
    return best;
}

std::vector<std::vector<int>> voiceProgression (const TypedProgression& p)
{
    std::vector<std::vector<int>> out;
    std::vector<int> prev;
    for (const auto& t : p.chords)
    {
        const auto& c = t.chord;
        // The root nearest middle C from below, G3..F#4.
        const int root = 55 + mod12 (c.root - 7);
        std::vector<int> base;
        for (int s : c.tones) base.push_back (root + s);
        auto best = nearestVoicing (base, prev);
        prev = best;
        if (c.bass >= 0)
        {
            const int low = best.front() - 7 - mod12 (best.front() - 7 - c.bass);
            best.insert (best.begin(), low);
        }
        out.push_back (best);
    }
    return out;
}

bool writeProgression (Act& act, const TypedProgression& p, double barPpq)
{
    if (! p.ok()) return false;
    // The finest grid the whole progression fits on, straight ones first.
    int rate = 0, steps = 0;
    for (int r : { 16, 8, 4, 24, 12, 6, 32, 48 })
    {
        const double perBar = barPpq * r / 4.0;
        bool whole = true;
        auto on = [&] (double bars) { const double s = bars * perBar; whole = whole && std::abs (s - std::round (s)) < 1.0e-4; };
        on (p.bars);
        for (const auto& c : p.chords) on (c.start);
        if (! whole || p.bars * perBar > 64.0 + 1.0e-6) continue;
        rate = r; steps = (int) std::lround (p.bars * perBar);
        break;
    }
    if (rate == 0 || steps < 1) return false;

    if (act.mode != Mode::Poly)
    {
        act.modeStash[(size_t) act.mode] = act.steps;
        act.mode = Mode::Poly;
    }
    for (auto& s : act.steps) s = GridStep();
    act.length          = steps;
    act.pageCount       = juce::jlimit (1, 4, (steps + 15) / 16);
    act.seqRateDivision = rate;
    act.gridSplit       = 1;
    act.octaveTranspose = 0;
    act.microTiming     = 0.0f;
    act.transportMode   = TransportMode::Forward;
    act.loops           = ParamLoops();
    act.motion          = ActMotion();
    act.chordFollow     = kFollowOff;
    for (auto& v : act.canon) v = CanonVoice();
    act.key   = p.key;
    act.scale = p.scale;

    const auto voiced = voiceProgression (p);
    const double perBar = barPpq * rate / 4.0;
    for (size_t i = 0; i < p.chords.size(); ++i)
    {
        const int at  = juce::jlimit (0, steps - 1, (int) std::lround (p.chords[i].start * perBar));
        const int end = juce::jlimit (at + 1, steps, (int) std::lround ((p.chords[i].start + p.chords[i].length) * perBar));
        for (int n : voiced[i]) act.steps[(size_t) at].notes.push_back (chordNote (n, end - at));
    }
    act.modeStash[(size_t) act.mode] = act.steps;
    return true;
}

void replaceChord (Act& act, const ActChord& at, const std::vector<int>& pitches)
{
    if (pitches.empty()) return;
    for (int s = at.step; s < juce::jmin (64, at.step + at.steps); ++s)
    {
        auto& notes = act.steps[(size_t) s].notes;
        if (notes.empty()) continue;
        const Note like = notes.front();
        notes.clear();
        for (int p : pitches)
        {
            Note n = like;
            n.pitch = juce::jlimit (0, 127, p);
            notes.push_back (n);
        }
    }
}

bool appendChord (Act& act, const std::vector<int>& pitches)
{
    const auto chords = chordsIn (act);
    const int len = actLength (act);
    int span = 16, from = 0;
    if (chords.empty()) { act.length = juce::jmax (len, span); span = juce::jmin (span, act.length); }
    else
    {
        span = chords.back().steps;
        from = len;
        if (from + span > 64) span = 64 - from;
        if (span < 1) return false;
        act.length = from + span;
    }
    act.pageCount = juce::jmax (act.pageCount, juce::jlimit (1, 4, (act.length + 15) / 16));
    for (int s = from; s < from + span; ++s) act.steps[(size_t) s] = GridStep();
    for (int p : pitches) act.steps[(size_t) from].notes.push_back (chordNote (p, span));
    return true;
}

// ===========================================================================

const char* chordKindName (ChordKind k)
{
    static const char* n[] = { "Triad", "7th", "9th", "Sus 2", "Sus 4", "6th" };
    return n[juce::jlimit (0, kNumChordKinds - 1, (int) k)];
}

std::vector<int> paletteChord (int key, Scale scale, int degree, bool borrowed, const PaletteShape& shape)
{
    // Chords stack thirds, which only means something with seven notes.
    Scale home = scale;
    const bool minor = isMinorish (scale);
    if (scaleDefinition (scale).count != 7) home = minor ? Scale::NaturalMinor : Scale::Major;
    if (borrowed) home = minor ? Scale::Major : Scale::NaturalMinor;

    std::vector<int> rows;
    switch (shape.kind)
    {
        case ChordKind::Triad:   rows = { 0, 2, 4 };       break;
        case ChordKind::Seventh: rows = { 0, 2, 4, 6 };    break;
        case ChordKind::Ninth:   rows = { 0, 2, 4, 6, 8 }; break;
        case ChordKind::Sus2:    rows = { 0, 1, 4 };       break;
        case ChordKind::Sus4:    rows = { 0, 3, 4 };       break;
        case ChordKind::Sixth:   rows = { 0, 2, 4, 5 };    break;
    }
    std::vector<int> out;
    for (int r : rows) out.push_back (rawSemitoneForRow (home, key, degree + r, juce::jlimit (1, 8, shape.octave)));
    for (int i = juce::jlimit (0, 2, shape.inversion); i > 0; --i)
    {
        out.front() += 12;
        std::sort (out.begin(), out.end());
    }
    if (shape.spread && out.size() > 1)
    {
        out[1] += 12;
        std::sort (out.begin(), out.end());
    }
    out.erase (std::unique (out.begin(), out.end()), out.end());
    out.erase (std::remove_if (out.begin(), out.end(), [] (int p) { return p < 0 || p > 127; }), out.end());
    return out;
}

} // namespace gridtheory
