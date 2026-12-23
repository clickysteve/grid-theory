// Cpu.cpp
//
// Scene "cpu": what one Grid Theory costs, in percent of one processor core.
//
//   UISnapshot x cpu [theme] [copies]
//
// Build it in Release: a Debug build is many times slower and says nothing.
// "audio" is processBlock on its own. "window" runs the real editor on the
// real timers for a few seconds, drawing what they asked to have redrawn the
// way macOS does (one rectangle round everything, 60 times a second).

#if __APPLE__
 #define Point CarbonPoint
 #define Component CarbonComponent
 #include <CoreFoundation/CoreFoundation.h>
 #undef Point
 #undef Component
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Generators.h"
#include "UI/Theme.h"
#include <cstdio>
#include <ctime>

using namespace gridtheory;

namespace
{
double threadMs()  { timespec t; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);  return t.tv_sec * 1000.0 + t.tv_nsec / 1.0e6; }
double processMs() { timespec t; clock_gettime (CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1.0e6; }

constexpr double kRate = 48000.0;
constexpr int    kBuffer = 128;

struct Head : juce::AudioPlayHead
{
    double ppq = 0.0;
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (120.0); i.setPpqPosition (ppq); i.setIsPlaying (playing);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        i.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
        return i;
    }
};

// Collects what the editor asks to have redrawn.
struct Dirty : juce::CachedComponentImage
{
    juce::RectangleList<int> area;
    juce::Component& c;
    explicit Dirty (juce::Component& comp) : c (comp) {}
    void paint (juce::Graphics& g) override { c.paintEntireComponent (g, true); }
    bool invalidateAll() override { area = c.getLocalBounds(); return true; }
    bool invalidate (const juce::Rectangle<int>& r) override { area.add (r); return true; }
    void releaseResources() override {}
};

struct Copy
{
    std::unique_ptr<GridTheoryProcessor> proc = std::make_unique<GridTheoryProcessor>();
    std::unique_ptr<juce::AudioProcessorEditor> ed;
    Head head;
    juce::AudioBuffer<float> audio { 2, kBuffer };
    juce::MidiBuffer midi;
    Dirty* dirty = nullptr;
    juce::Image canvas;
    double due = 0.0;

    explicit Copy (Mode mode)
    {
        proc->setActMode (0, mode);
        auto& a = proc->getProject().acts[0];
        a.length = 16;
        a.gen.seed = 7;
        generateAct (a, a.gen, nullptr);
        proc->setPlayHead (&head);
        proc->prepareToPlay (kRate, kBuffer);
    }
    ~Copy() { ed.reset(); proc->setPlayHead (nullptr); }

    void block()
    {
        midi.clear();
        proc->processBlock (audio, midi);
        if (head.playing) head.ppq += kBuffer / kRate * 2.0;
    }
    void open()
    {
        ed.reset (proc->createEditor());
        ed->setVisible (true);
        auto d = std::make_unique<Dirty> (*ed);
        dirty = d.get();
        ed->setCachedComponentImage (d.release());
        canvas = juce::Image (juce::Image::ARGB, ed->getWidth() * 2, ed->getHeight() * 2, true);
        dirty->invalidateAll();
        draw();
    }
    // Returns the share of the window that was redrawn.
    double draw()
    {
        if (dirty == nullptr || dirty->area.isEmpty()) return 0.0;
        const auto r = dirty->area.getBounds().getIntersection (ed->getLocalBounds());
        dirty->area.clear();
        juce::Graphics g (canvas);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        g.reduceClipRegion (r);
        ed->paintEntireComponent (g, true);
        return (double) (r.getWidth() * r.getHeight()) / (ed->getWidth() * ed->getHeight());
    }
};

double audioPercent (Copy& c, bool playing, double seconds)
{
    c.head.playing = playing;
    for (int i = 0; i < 400; ++i) c.block();
    const int n = (int) (seconds * kRate / kBuffer);
    const double t0 = threadMs();
    for (int i = 0; i < n; ++i) c.block();
    return (threadMs() - t0) / (seconds * 10.0);
}

void live (std::vector<std::unique_ptr<Copy>>& copies, bool playing, double seconds, const char* name)
{
    for (auto& c : copies) c->head.playing = playing;
    double audio = 0.0, paint = 0.0, share = 0.0;
    int frames = 0;
    const double start = juce::Time::getMillisecondCounterHiRes(), t0 = threadMs(), p0 = processMs();
    for (auto& c : copies) c->due = start;
    double nextFrame = start;
    for (;;)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - start > seconds * 1000.0) break;
        double t = threadMs();
        for (auto& c : copies)
            while (c->due < now) { c->block(); c->due += kBuffer / kRate * 1000.0; }
        audio += threadMs() - t;
        if (now >= nextFrame)
        {
            nextFrame += 1000.0 / 60.0;
            t = threadMs();
            for (auto& c : copies) { share += c->draw(); ++frames; }
            paint += threadMs() - t;
        }
       #if JUCE_MAC
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.002, false);
       #endif
    }
    const double ms = juce::Time::getMillisecondCounterHiRes() - start;
    const double all = threadMs() - t0, whole = processMs() - p0;
    std::printf ("  %-26s total %5.2f%%  audio %5.2f  drawing %5.2f  timers %5.2f  other threads %5.2f  (redraws %4.1f%% of the window per frame)\n",
                 name, whole / ms * 100.0, audio / ms * 100.0, paint / ms * 100.0, (all - audio - paint) / ms * 100.0,
                 (whole - all) / ms * 100.0, frames > 0 ? share / frames * 100.0 : 0.0);
}
}

int runCpu (int n)
{
    n = juce::jlimit (1, 32, n);
    const std::pair<Mode, const char*> modes[] = { { Mode::Mono, "Mono" }, { Mode::Poly, "Poly" }, { Mode::Drum, "Drum" } };
    std::printf ("audio thread, one copy, %d samples at %.0f Hz:\n", kBuffer, kRate);
    for (const auto& [m, name] : modes)
    {
        Copy c (m);
        const double off = audioPercent (c, false, 15.0), on = audioPercent (c, true, 15.0);
        std::printf ("  %-5s stopped %.3f%%  playing %.3f%%\n", name, off, on);
    }
    {
        std::vector<std::unique_ptr<Copy>> none;
        std::printf ("(the measuring loop with nothing in it:)\n");
        live (none, false, 1.5, "nothing");
    }
    for (const auto& [m, name] : modes)
    {
        std::vector<std::unique_ptr<Copy>> one;
        one.push_back (std::make_unique<Copy> (m));
        std::printf ("%s, one copy:\n", name);
        live (one, false, 2.0, "no window, stopped");
        one[0]->open();
        live (one, false, 2.0, "window open, stopped");
        live (one, true,  2.5, "window open, playing");
    }
    std::vector<std::unique_ptr<Copy>> many;
    for (int i = 0; i < n; ++i) many.push_back (std::make_unique<Copy> (modes[(size_t) i % 3].first));
    std::printf ("%d copies:\n", n);
    live (many, false, 2.0, "no windows, stopped");
    live (many, true,  2.0, "no windows, playing");
    for (auto& c : many) c->open();
    live (many, true,  2.5, "all windows open, playing");
    return 0;
}
