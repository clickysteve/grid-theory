// Instances.cpp
//
// Scene "instances": several copies of Grid Theory in one process, used the way
// Logic uses them. No picture.
//
//   UISnapshot x instances [theme] [seconds]
//
// Logic hosts every copy in one helper process, and asks for a copy's state on
// a WORKER thread (512 KB of stack) whenever the main thread is held up, e.g.
// by the mouse in a plugin window. v0.33.0 and older crashed there.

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
#include <atomic>
#include <cstdio>
#include <functional>
#include <mutex>
#include <pthread.h>
#include <thread>

using namespace gridtheory;

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush (stdout);
    if (! ok) ++failures;
}

// Runs f on a thread with the stack a dispatch worker has.
struct SmallThread
{
    std::function<void()> f;
    pthread_t t {};
    explicit SmallThread (std::function<void()> fn) : f (std::move (fn))
    {
        pthread_attr_t a;
        pthread_attr_init (&a);
        pthread_attr_setstacksize (&a, 512 * 1024);
        pthread_create (&t, &a, [] (void* p) -> void* { static_cast<SmallThread*> (p)->f(); return nullptr; }, this);
        pthread_attr_destroy (&a);
    }
    ~SmallThread() { pthread_join (t, nullptr); }
};

struct Head : juce::AudioPlayHead
{
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (120.0); i.setPpqPosition (ppq); i.setIsPlaying (true);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return i;
    }
};

void pump (double ms)
{
   #if JUCE_MAC
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, ms / 1000.0, false);
   #else
    juce::Thread::sleep ((int) ms);
   #endif
}

struct Copy
{
    std::unique_ptr<GridTheoryProcessor> proc = std::make_unique<GridTheoryProcessor>();
    std::unique_ptr<juce::AudioProcessorEditor> ed;
    Head head;

    explicit Copy (Mode mode)
    {
        proc->setActMode (0, mode);
        for (int i = 0; i < 16; ++i)
        {
            auto& a = proc->getProject().acts[(size_t) i];
            a.mode = mode; a.length = 64; a.gen.seed = (juce::uint32) (7 + i);
            generateAct (a, a.gen, nullptr);
        }
        proc->setPlayHead (&head);
        proc->prepareToPlay (48000.0, 128);
    }
    ~Copy() { close(); proc->setPlayHead (nullptr); }
    void close() { if (ed != nullptr) proc->editorBeingDeleted (ed.get()); ed.reset(); }   // what a host does
    void open() { ed.reset (proc->createEditorIfNeeded()); ed->setVisible (true); }
    void draw() { if (ed != nullptr) ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f); }
};
}

int runInstances (double seconds)
{
    Copy a (Mode::Poly), b (Mode::Drum);

    std::printf ("state on a worker thread:\n");
    std::fflush (stdout);
    juce::MemoryBlock blobA, blobB, again;
    { SmallThread t ([&] { a.proc->getStateInformation (blobA); b.proc->getStateInformation (blobB); }); }
    check (blobA.getSize() > 1000 && blobB.getSize() > 1000, "both copies save");
    // Loading fills in the stored copy of the current mode's pattern, so compare
    // states that have been through it once.
    for (auto* m : { &blobA, &blobB })
    {
        auto c = std::make_unique<GridTheoryProcessor>();
        c->setStateInformation (m->getData(), (int) m->getSize());
        c->getStateInformation (*m);
    }
    std::printf ("  a full Project saves as %d KB\n", (int) blobA.getSize() / 1024);
    { SmallThread t ([&] { b.proc->setStateInformation (blobA.getData(), (int) blobA.getSize()); b.proc->getStateInformation (again); }); }
    check (again == blobA, "what was loaded is what is saved");
    if (again != blobA && std::getenv ("GT_DUMP") != nullptr)
    {
        juce::File dir (std::getenv ("GT_DUMP"));
        dir.getChildFile ("a.xml").replaceWithText (juce::AudioProcessor::getXmlFromBinary (blobA.getData(), (int) blobA.getSize())->toString());
        dir.getChildFile ("b.xml").replaceWithText (juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize())->toString());
    }
    { SmallThread t ([&] { a.proc->pushUndoSnapshot(); }); }
    check (a.proc->canUndo(), "undo snapshot");

    std::printf ("with a window open:\n");
    b.open();
    { SmallThread t ([&] { b.proc->setStateInformation (blobB.getData(), (int) blobB.getSize()); b.proc->getStateInformation (again); }); }
    check (again == blobB, "a state loaded behind the window's back is saved straight away");
    for (int i = 0; i < 20; ++i) pump (10);
    b.proc->getStateInformation (again);
    check (again == blobB && b.proc->getProject().acts[0].mode == Mode::Drum, "and is in place once the window has caught up");

    std::printf ("two windows:\n");
    a.open();
    auto* lf = &juce::LookAndFeel::getDefaultLookAndFeel();
    a.close();
    check (&juce::LookAndFeel::getDefaultLookAndFeel() == lf, "closing one leaves the other its look");
    a.open();

    std::printf ("everything at once, %.0f s:\n", seconds);
    std::fflush (stdout);
    std::atomic<bool> stop { false };
    std::atomic<int> saves { 0 }, loads { 0 };
    std::atomic<double> worst { 0.0 }, saveMs { 0.0 };
    auto audio = [&] (Copy& c)
    {
        juce::AudioBuffer<float> buf (2, 128);
        juce::MidiBuffer midi;
        while (! stop)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            midi.clear();
            c.proc->processBlock (buf, midi);
            c.head.ppq += 128.0 / 48000.0 * 2.0;
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (ms > worst.load()) worst = ms;
            juce::Thread::sleep (1);
        }
    };
    auto save = [&] (Copy& c)
    {
        juce::MemoryBlock m;
        while (! stop)
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            m.reset();
            c.proc->getStateInformation (m);
            saveMs = saveMs.load() + juce::Time::getMillisecondCounterHiRes() - t0;
            ++saves;
        }
    };
    int frames = 0;
    {
        std::thread a1 ([&] { audio (a); }), a2 ([&] { audio (b); });
        {
            SmallThread s1 ([&] { save (a); });
            SmallThread s2 ([&] { while (! stop) { b.proc->setStateInformation ((loads % 2 ? blobA : blobB).getData(), (int) (loads % 2 ? blobA : blobB).getSize()); ++loads; juce::Thread::sleep (20); } });
            // Copies made on another thread while these run (JUCE wants them
            // destroyed on this one).
            std::mutex madeLock;
            std::vector<std::unique_ptr<GridTheoryProcessor>> made;
            std::thread s3 ([&]
            {
                while (! stop)
                {
                    auto p = std::make_unique<GridTheoryProcessor>();
                    juce::MemoryBlock m;
                    p->getStateInformation (m);
                    { const std::lock_guard<std::mutex> l (madeLock); made.push_back (std::move (p)); }
                    juce::Thread::sleep (30);
                }
            });
            const double end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
            while (juce::Time::getMillisecondCounterHiRes() < end)
            {
                pump (4);
                { const std::lock_guard<std::mutex> l (madeLock); made.clear(); }
                for (auto* c : { &a, &b })
                {
                    c->proc->editProject ([&] (Project& p)
                    {
                        auto& notes = p.acts[(size_t) (frames % 16)].steps[(size_t) (frames % 64)].notes;
                        if (notes.size() > 3) notes.clear(); else { Note n; n.pitch = 48 + frames % 24; notes.push_back (n); }
                        return true;
                    });
                    if (frames % 7 == 0) c->proc->undo();
                    c->draw();
                }
                if (frames % 25 == 24) { a.close(); a.open(); }
                ++frames;
            }
            stop = true;
            s3.join();
        }
        a1.join(); a2.join();
    }
    std::printf ("  %d saves (%.1f ms each), %d loads, %d frames; longest audio block %.2f ms (a buffer is 2.67)\n",
                 saves.load(), saveMs.load() / juce::jmax (1, saves.load()), loads.load(), frames, worst.load());
    check (true, "still here");
    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
