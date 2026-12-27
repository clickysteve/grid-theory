// SequenceViews.h
//
// Three more ways to look at the sequence the Act grid shows, in the grid's
// place and with the same clicks and drags (PatternEdit.h):
//
//   Orbit   the Act as rings. Drum: one ring per drum, each as long as its own
//           loop. Mono / Poly: level, pitch and rhythm, each its own loop.
//           Arp: the keys as a circle with the walk drawn through it.
//   Dive    the Song, a Block, an Act and one step as one sheet to zoom into.
//   Ahead   what is about to play, run past a fixed line by a real Sequencer
//           (Forecast.h): solid will play, hollow will be skipped.
//
// The editor calls tick() 60 times a second. Nothing is painted unless
// something moved.

#pragma once

#include <JuceHeader.h>
#include "../Forecast.h"
#include "../PatternEdit.h"
#include "../Sequencer.h"
#include "ActGridComponent.h"

namespace gridtheory
{

class SequenceViews : public juce::Component, public juce::TooltipClient
{
public:
    SequenceViews (Project&, StateLockType&, Sequencer&, ActGridComponent&);

    void setView (SeqView v);              // Grid = nothing to show here
    SeqView getView() const { return view; }
    void tick();
    // Arp: the key sounding now, before the Act's octave; -1 = none.
    int  soundingPitch() const { return sounding; }

    std::function<void()>    onBeginEdit, onChanged;
    std::function<void (int)> onPickAct, onPickBlock;
    std::function<void (int channel, int pitch, float velocity)> onPreviewNote;
    std::function<bool (const juce::MouseEvent&)> onPress;    // sees a press first; true = it was not for the view
    std::function<void (int songCell, juce::Point<int>)>  onSongCellMenu;
    std::function<void (int blockCell, juce::Point<int>)> onBlockCellMenu;

    bool goOut();                          // Dive: one level out. False = already at the top
    void zoomOrScroll (int rows);          // the rail's arrows
    void say (const juce::String&);        // one line, for a moment, to answer something just done
    // tools/ui-snapshot
    void settle();                         // finish every movement at once
    void setDepth (int d) { depth = juce::jlimit (0, 3, d); }
    int  getDepth() const { return depth; }
    juce::Point<float> pointFor (int step, int pitchOrLane);
    juce::Point<float> placeOnRing (int ring, int place);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

private:
    Project&          project;
    StateLockType&    stateLock;
    Sequencer&        seq;
    ActGridComponent& grid;
    SeqView view = SeqView::Grid;

    const Act& act() const    { return project.acts[(size_t) actIndex()]; }
    int  actIndex() const     { return juce::jlimit (0, 15, grid.getCurrentActIndex()); }

    // ---- What is under the mouse ------------------------------------------
    struct Hit
    {
        enum class Kind { None, Note, Whole, Key, Name, LoopLess, LoopMore, Group, Cell, Crumb };
        Kind  kind = Kind::None;
        int   act = 0;
        int   step = 0, pitch = 60;    // Note: the drum's or row's pitch. Whole: every note of the step
        int   ring = -1, lane = -1;
        int   group = -1, cell = -1;
        bool  end = false;             // on a note's right edge
        bool  source = false;          // a place of the pitch or level loop: it has no rhythm to change
        DragValue what = DragValue::Level;
        bool  whatFixed = false;
        float span = 110.0f, row = 14.0f, stepW = 20.0f;
    };
    Hit hitAt (juce::Point<float>);
    Hit hitOrbit (juce::Point<float>);
    Hit hitDive (juce::Point<float>);
    Hit hitAhead (juce::Point<float>);

    // ---- A press on a note ------------------------------------------------
    struct Grab
    {
        bool on = false, had = false, moved = false, snapped = false;
        Hit  hit;
        int  act = 0, step = 0, pitch = 60, lengthWas = 1;
        DragValue what = DragValue::Level;
        GridStep  was;
        juce::Point<float> from;
    } grab;
    void press (const Hit&, juce::Point<float>, bool select);
    void beginEdit();
    void edited();
    void change (const std::function<void (Act&)>&, int actIdx);
    juce::String said;
    juce::uint32 saidMs = 0;

    // ---- Shared bits ------------------------------------------------------
    struct Rows { int lo = 0, count = 10; };       // scale rows from octave 0, or drums
    Rows fittedRows (int actIdx);                  // grows with the notes, never jumps about
    std::array<Rows, 16> fitted;
    std::array<bool, 16> fittedOn {};
    int  pitchOf (const Act&, Rows, int row) const;
    int  rowOf (const Act&, Rows, int pitch) const;
    juce::Colour noteColour (const Act&, int lane) const;
    int  playStep (int lane) const;                // of the open Act, -1 = not playing
    int  selectedLane() const;
    void select (int actIdx, int step, int pitch);
    int  chosenLane = 0;
    void paintNames (juce::Graphics&, juce::Rectangle<int> area, Rows, int height);
    juce::String rowName (const Act&, Rows, int row) const;

    juce::uint64 lastLook = 0, lastPlay = 0;
    int  ticks = 0;
    bool moving = false;                           // something is still easing into place

    // ---- Orbit ------------------------------------------------------------
    struct Ring
    {
        enum class Kind { Drum, Rhythm, Pitch, Level, Keys } kind = Kind::Drum;
        int   lane = 0, count = 16, now = -1;
        float r = 0, h = 0;
        juce::String name;
    };
    struct OrbitPlace { float cx = 0, cy = 0, R = 0; int listW = 0; };
    OrbitPlace orbitPlace() const;
    std::vector<Ring> rings();                     // from the centre out
    std::vector<int>  keyRows() const;
    int  chosenRing = 2;
    std::array<float, 32> ringH {};
    void paintOrbit (juce::Graphics&);
    void paintRingList (juce::Graphics&, const std::vector<Ring>&);
    juce::Rectangle<int> listRow (int index, int count) const;
    std::vector<int> walk;                         // the arp's route, in pitches
    std::vector<int> pool;
    void refreshWalk();

    // ---- Dive -------------------------------------------------------------
    struct DiveCell  { int act = 0, cell = -1; bool carried = false; };
    struct DiveGroup { juce::String name; int song = -1, block = -1; std::vector<DiveCell> cells; };
    std::vector<DiveGroup> groups;
    void refreshGroups();
    void openAtCurrentAct();
    int  depth = 2, atGroup = 0, atCell = 0, atRow = 0, atStep = 0;
    struct Camera { double x = 0, y = 0, z = 0; } camera;
    using RectD = juce::Rectangle<double>;
    static constexpr int kCrumbH = 30;
    RectD sheet() const { return { 0.0, 0.0, (double) getWidth(), (double) juce::jmax (60, getHeight() - kCrumbH) }; }
    static RectD tile (RectD, int index, int count);
    RectD groupRect (int g) const;
    RectD cellRect (int g, int c) const;
    RectD stepRect (RectD cell, const Act&, Rows, int row, int step) const;
    Camera target();
    juce::Rectangle<float> onScreen (RectD) const;
    void moveCamera (bool atOnce);
    void goTo (int newDepth);
    void paintDive (juce::Graphics&);
    void paintDiveAct (juce::Graphics&, int g, int c, bool live);
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> crumbs() const;
    juce::uint32 wheelMs = 0;

    // ---- Ahead ------------------------------------------------------------
    Forecast forecast;
    std::vector<ForecastNote> coming;              // the forecast, and what has just played
    void feedForecast (bool changed);
    double pos = 0.0, forecastAtPos = 0.0;
    int    forecastTicks = 0, forecastAct = -1;
    bool   playing = false, wasPlaying = false;
    int    sounding = -1;
    struct AheadPlace { int lab = 0, footer = 28; float cw = 26, line = 0, rh = 20; Rows rows; };
    AheadPlace aheadPlace();
    int  stepAhead (int lane, int column) const;
    void paintAhead (juce::Graphics&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequenceViews)
};

} // namespace gridtheory
