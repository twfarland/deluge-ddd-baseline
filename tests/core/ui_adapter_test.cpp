// SPDX-License-Identifier: GPL-3.0-or-later
#include "CppUTest/TestHarness.h"

#include "semantic_ui.hpp"

#include <vector>

using namespace deluge::core;
using namespace deluge::adapters::ui;

TEST_GROUP(T029_SemanticUiAdapters) {};

TEST(T029_SemanticUiAdapters, Core012StoppedOnlyStepAuditionVsDedicatedAudition) {
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(96), {});
    ClipGridViewState view{};
    view.ticksPerCol = 6;
    view.basePitch = 60;

    // Stopped: pressing empty step pad emits ToggleStepHead AND AuditionPitch(on=true).
    view.transportRunning = false;
    auto stoppedActions = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{0, 0}, true);
    CHECK_EQUAL(2U, stoppedActions.size());
    CHECK_TRUE(std::holds_alternative<ToggleStepHeadAction>(stoppedActions[0]));
    CHECK_TRUE(std::holds_alternative<AuditionPitchAction>(stoppedActions[1]));
    CHECK_TRUE(std::get<AuditionPitchAction>(stoppedActions[1]).on);

    // Release while stopped emits AuditionPitch(on=false).
    auto relStopped = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{0, 0}, false);
    CHECK_EQUAL(1U, relStopped.size());
    CHECK_FALSE(std::get<AuditionPitchAction>(relStopped[0]).on);

    // Running: ordinary step pad entry emits ToggleStepHead ONLY (no unsolicited audition!).
    view.transportRunning = true;
    auto runningActions = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{2, 0}, true);
    CHECK_EQUAL(1U, runningActions.size());
    CHECK_TRUE(std::holds_alternative<ToggleStepHeadAction>(runningActions[0]));

    // Dedicated audition pad works even while transport is running!
    auto dedicatedAud = SemanticGestureInterpreter::handleAuditionPad(view, 4, true);
    CHECK_EQUAL(1U, dedicatedAud.size());
    CHECK_TRUE(std::holds_alternative<AuditionPitchAction>(dedicatedAud[0]));
    CHECK_EQUAL(64, std::get<AuditionPitchAction>(dedicatedAud[0]).pitch.value());
    CHECK_TRUE(std::get<AuditionPitchAction>(dedicatedAud[0]).on);
}

TEST(T029_SemanticUiAdapters, Core003HeadTailShortenAndHeldExtensionDistinction) {
    std::vector<Note> notes;
    // Finite note at tick 0, duration 18 (cols 0=Head, 1=Tail, 2=Tail at ticksPerCol=6).
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(18)}, Always{}));
    // SustainedLoop drone on row 2 (pitch 62).
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(62),
                                  *Velocity::create(90), SustainedLoop{}, Always{}));
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(96), notes);

    ClipGridViewState view{};
    view.ticksPerCol = 6;
    view.basePitch = 60;

    // Grid view model distinguishes NoteHead, NoteTail, and SustainedDrone without mutating Clip.
    const auto grid = renderClipGridView(clip, view, *TickPosition::create(12));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteHead), static_cast<int>(grid.cells[0][0]));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteTail), static_cast<int>(grid.cells[0][1]));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteTail), static_cast<int>(grid.cells[0][2]));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::Empty), static_cast<int>(grid.cells[0][3]));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::SustainedDrone), static_cast<int>(grid.cells[2][0]));
    CHECK_EQUAL(static_cast<int>(PadVisualRole::SustainedDrone), static_cast<int>(grid.cells[2][15]));
    CHECK_TRUE(grid.playheadCol.has_value());
    CHECK_EQUAL(2U, *grid.playheadCol);

    // Pressing occupied tail (col 2, tick 12) emits ShortenNoteTailAction to duration 12.
    auto tailPress = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{2, 0}, true);
    CHECK_EQUAL(1U, tailPress.size());
    CHECK_TRUE(std::holds_alternative<ShortenNoteTailAction>(tailPress[0]));
    CHECK_EQUAL(12U, std::get<ShortenNoteTailAction>(tailPress[0]).newDuration.value());

    // Holding head pad (col 0) and pressing col 5 emits ExtendHeldNoteAction (duration = 36 = 6 cols).
    view.heldHeadPad = PadCoord{0, 0};
    view.selectedNote = *NoteId::create(1);
    auto extPress = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{5, 0}, true);
    CHECK_EQUAL(1U, extPress.size());
    CHECK_TRUE(std::holds_alternative<ExtendHeldNoteAction>(extPress[0]));
    CHECK_EQUAL(36U, std::get<ExtendHeldNoteAction>(extPress[0]).newDuration.value());
}

TEST(T029_SemanticUiAdapters, OledAndClassicNumericDisplayAdaptersReflectSelectionWithoutMutatingClip) {
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(7), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)},
                                  LatchedPercent{*Percent::create(50)}));
    notes.push_back(*Note::create(*NoteId::create(8), *TickPosition::create(6), *Pitch::create(64),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)},
                                  *Iteration::create(2, 4)));
    const auto clip = *Clip::create(*ClipId::create(3), *TickDuration::create(24), notes);

    ClipGridViewState view{};
    view.crossScreenEnabled = true;
    view.selectedNote = *NoteId::create(7);

    const auto oled = renderOledDisplay(clip, view);
    CHECK_TRUE(oled.title == "CLIP 3");
    CHECK_TRUE(oled.detail == "PROB 50% LATCHING");
    CHECK_TRUE(oled.statusTag == "STOP XSCR");

    const auto num = renderNumericDisplay(clip, view);
    CHECK_EQUAL('5', num.chars[0]);
    CHECK_EQUAL('0', num.chars[1]);
    CHECK_TRUE(num.dots[1]); // Official 4.0 numeric latching dot!

    // Switch selection to iteration note 8.
    view.selectedNote = *NoteId::create(8);
    const auto oledIter = renderOledDisplay(clip, view);
    CHECK_TRUE(oledIter.detail == "ITER 2 OF 4");
    const auto numIter = renderNumericDisplay(clip, view);
    CHECK_EQUAL('2', numIter.chars[0]);
    CHECK_EQUAL('O', numIter.chars[1]);
    CHECK_EQUAL('F', numIter.chars[2]);
    CHECK_EQUAL('4', numIter.chars[3]);
}

TEST(T029_SemanticUiAdapters, WrappedTailRenderingAuditionReleaseOnTransportStartAndSafeHeldExtension) {
    // Regression 1: Wrapped finite note (onset=84, dur=24 in loop=96) wraps tail onto [0, 12) (cols 0 and 1).
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(84), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(24)}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(30), *Pitch::create(62),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)}, Always{}));
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(96), notes);

    ClipGridViewState view{};
    view.ticksPerCol = 6;
    view.basePitch = 60;

    const auto grid = renderClipGridView(clip, view);
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteHead), static_cast<int>(grid.cells[0][14])); // tick 84
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteTail), static_cast<int>(grid.cells[0][15])); // tick 90
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteTail), static_cast<int>(grid.cells[0][0]));  // wrapped tick 0
    CHECK_EQUAL(static_cast<int>(PadVisualRole::NoteTail), static_cast<int>(grid.cells[0][1]));  // wrapped tick 6
    CHECK_EQUAL(static_cast<int>(PadVisualRole::Empty), static_cast<int>(grid.cells[0][2]));     // tick 12

    // Pressing wrapped tail at col 1 (tick 6) shortens note 1 from 24 to (96 - 84) + 6 = 18.
    auto shortenWrapped = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{1, 0}, true);
    CHECK_EQUAL(1U, shortenWrapped.size());
    CHECK_TRUE(std::holds_alternative<ShortenNoteTailAction>(shortenWrapped[0]));
    CHECK_EQUAL(18U, std::get<ShortenNoteTailAction>(shortenWrapped[0]).newDuration.value());

    // Regression 2: Mismatched selectedNote (later tick / different row) must NOT underflow ExtendHeldNoteAction.
    view.heldHeadPad = PadCoord{0, 0};
    view.selectedNote = *NoteId::create(2); // on row 2, tick 30 > tick 12!
    auto safePress = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{2, 0}, true);
    CHECK_TRUE(!safePress.empty());
    CHECK_FALSE(std::holds_alternative<ExtendHeldNoteAction>(safePress[0]));
    CHECK_TRUE(std::holds_alternative<ToggleStepHeadAction>(safePress[0]));

    // Regression 3: Pressing pad while stopped starts audition; releasing AFTER transport starts still releases audition.
    view.heldHeadPad.reset();
    view.activeStepAudition.reset();
    view.transportRunning = false;
    auto pressStopped = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{3, 0}, true);
    CHECK_EQUAL(2U, pressStopped.size());
    CHECK_TRUE(std::holds_alternative<AuditionPitchAction>(pressStopped[1]));
    CHECK_TRUE(std::get<AuditionPitchAction>(pressStopped[1]).on);

    view.transportRunning = true; // Transport starts while pad is still held!
    auto releaseWhileRunning = SemanticGestureInterpreter::handleGridPad(clip, view, PadCoord{3, 0}, false);
    CHECK_EQUAL(1U, releaseWhileRunning.size());
    CHECK_TRUE(std::holds_alternative<AuditionPitchAction>(releaseWhileRunning[0]));
    CHECK_FALSE(std::get<AuditionPitchAction>(releaseWhileRunning[0]).on);
}
