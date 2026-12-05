// SPDX-License-Identifier: GPL-3.0-or-later
#include "CppUTest/TestHarness.h"

#include "musical_tools.hpp"

#include <array>
#include <limits>
#include <numeric>
#include <vector>

using namespace deluge::core;

TEST_GROUP(T027_MusicalTools) {};

TEST(T027_MusicalTools, ClipShiftWrapsPositionsPreservesTailsAndIsReversible) {
    // CORE-005: finite gate + sustained drone note, shifted by zoom-dependent step ticks.
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(10)}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(18), *Pitch::create(64),
                                  *Velocity::create(90), FiniteGate{*TickDuration::create(12)}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(3), *TickPosition::create(0), *Pitch::create(48),
                                  *Velocity::create(80), SustainedLoop{}, Always{}));

    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(24), notes);

    // Shift right by 6 ticks (zoom-dependent step size = 1/16th at 24 TPQN).
    auto right = shiftClipHorizontal(clip, 6);
    CHECK_TRUE(right.has_value());
    CHECK_EQUAL(3U, right->after.notes().size());
    // Note 1: 0 -> 6 (duration 10 preserved)
    // Note 2: 18 -> 0 (wrapped! duration 12 tail preserved across loop boundary)
    // Note 3: SustainedLoop drone remains at onset 0 (invariant: full-loop drone)
    bool sawN1 = false, sawN2 = false, sawN3 = false;
    for (const auto& n : right->after.notes()) {
        if (n.id() == *NoteId::create(1)) {
            CHECK_EQUAL(6U, n.onset().value());
            CHECK_TRUE(std::holds_alternative<FiniteGate>(n.articulation()));
            CHECK_EQUAL(10U, std::get<FiniteGate>(n.articulation()).duration.value());
            sawN1 = true;
        } else if (n.id() == *NoteId::create(2)) {
            CHECK_EQUAL(0U, n.onset().value());
            CHECK_TRUE(std::holds_alternative<FiniteGate>(n.articulation()));
            CHECK_EQUAL(12U, std::get<FiniteGate>(n.articulation()).duration.value());
            sawN2 = true;
        } else if (n.id() == *NoteId::create(3)) {
            CHECK_EQUAL(0U, n.onset().value());
            CHECK_TRUE(std::holds_alternative<SustainedLoop>(n.articulation()));
            sawN3 = true;
        }
    }
    CHECK_TRUE(sawN1 && sawN2 && sawN3);

    // Metamorphic: shifting back by -6 restores exact semantic Clip.
    auto back = shiftClipHorizontal(right->after, -6);
    CHECK_TRUE(back.has_value());
    CHECK_TRUE(back->after == clip);

    // Metamorphic: rotating by full loop (24 ticks) or -24 ticks is identity.
    auto fullRot = shiftClipHorizontal(clip, 24);
    CHECK_TRUE(fullRot.has_value());
    CHECK_TRUE(fullRot->after == clip);
}

TEST(T027_MusicalTools, AutomationRejectsStutterAndSupportsReversibleRegionEdits) {
    // CORE-010: Original official 4.x stutter is NOT automatable (reject community parity).
    CHECK_FALSE(isAutomatableParam(AutomationParamId::StutterRate));
    auto badStutter = AutomationLane::create(AutomationParamId::StutterRate, *TickDuration::create(24), {});
    CHECK_FALSE(badStutter.has_value());
    CHECK_EQUAL(static_cast<int>(MusicalToolError::NonAutomatableParameter), static_cast<int>(badStutter.error()));

    // Valid LPF cutoff lane with 4 nodes.
    const std::array<AutomationNode, 4> initNodes = {
        AutomationNode{*TickPosition::create(0), 100, true},
        AutomationNode{*TickPosition::create(6), 400, true},
        AutomationNode{*TickPosition::create(12), 800, false},
        AutomationNode{*TickPosition::create(18), 200, true},
    };
    const auto lane = *AutomationLane::create(AutomationParamId::LpfFreq, *TickDuration::create(24), initNodes);

    // Copy [0, 12) and paste at 12 (replaces [12, 24)).
    auto clipb = copyAutomationRegion(lane, *TickPosition::create(0), *TickPosition::create(12));
    CHECK_TRUE(clipb.has_value());
    CHECK_EQUAL(2U, clipb->relativeNodes.size());
    CHECK_EQUAL(0U, clipb->relativeNodes[0].position.value());
    CHECK_EQUAL(6U, clipb->relativeNodes[1].position.value());

    auto pasted = pasteAutomationRegion(lane, *clipb, *TickPosition::create(12));
    CHECK_TRUE(pasted.has_value());
    CHECK_TRUE(pasted->before == lane); // Reversible!
    CHECK_EQUAL(4U, pasted->after.nodes().size());
    CHECK_EQUAL(100, pasted->after.nodes()[2].value);
    CHECK_EQUAL(400, pasted->after.nodes()[3].value);

    // Delete [6, 18) removes nodes at 6 and 12, leaving 0 and 18.
    auto deleted = deleteAutomationRegion(lane, *TickPosition::create(6), *TickPosition::create(18));
    CHECK_TRUE(deleted.has_value());
    CHECK_TRUE(deleted->before == lane);
    CHECK_EQUAL(2U, deleted->after.nodes().size());
    CHECK_EQUAL(0U, deleted->after.nodes()[0].position.value());
    CHECK_EQUAL(18U, deleted->after.nodes()[1].position.value());

    // Shift automation lane in lockstep with clip shift (+6 then -6 restores original).
    auto shifted = shiftAutomationLane(lane, 6);
    CHECK_TRUE(shifted.has_value());
    CHECK_EQUAL(0U, shifted->after.nodes()[0].position.value());
    CHECK_EQUAL(200, shifted->after.nodes()[0].value); // Wrapped from 18 -> 0!
    auto unshifted = shiftAutomationLane(shifted->after, -6);
    CHECK_TRUE(unshifted.has_value());
    CHECK_TRUE(unshifted->after == lane);
}

TEST(T027_MusicalTools, EuclideanGeneratorSupportsLengthEventsAndRotation) {
    // CORE-011: Classic tresillo E(8, 3, 0) = [1,0,0,1,0,0,1,0].
    auto e83 = generateEuclideanPattern(EuclideanSpec{8, 3, 0});
    CHECK_TRUE(e83.has_value());
    const std::array<bool, 8> expectedTresillo = {true, false, false, true, false, false, true, false};
    CHECK_EQUAL(8U, e83->size());
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK_EQUAL(expectedTresillo[i], (*e83)[i]);
    }

    // Rotation by +1 shifts every onset right by 1 modulo 8.
    auto e83Rot1 = generateEuclideanPattern(EuclideanSpec{8, 3, 1});
    CHECK_TRUE(e83Rot1.has_value());
    for (std::size_t i = 0; i < 8; ++i) {
        CHECK_EQUAL((*e83)[i], (*e83Rot1)[(i + 1) % 8]);
    }

    // Metamorphic: rotation by `steps` is identity; count of active steps == `events`.
    auto e13_5 = generateEuclideanPattern(EuclideanSpec{13, 5, 0});
    auto e13_5_full = generateEuclideanPattern(EuclideanSpec{13, 5, 13});
    CHECK_TRUE(e13_5.has_value() && e13_5_full.has_value());
    CHECK_TRUE(*e13_5 == *e13_5_full);
    std::uint32_t ones = 0;
    for (bool b : *e13_5) {
        if (b) ++ones;
    }
    CHECK_EQUAL(5U, ones);

    // Invalid specs rejected cleanly.
    CHECK_FALSE(generateEuclideanPattern(EuclideanSpec{0, 0, 0}).has_value());
    CHECK_FALSE(generateEuclideanPattern(EuclideanSpec{8, 9, 0}).has_value());

    // Build an independent Kit row Clip (length = 5 steps * 6 ticks = 30 ticks, 3 events).
    auto rowClip = generateEuclideanRowClip(
        *ClipId::create(10), *TickDuration::create(6), EuclideanSpec{5, 3, 0},
        *Pitch::create(36), *Velocity::create(110));
    CHECK_TRUE(rowClip.has_value());
    CHECK_EQUAL(30U, rowClip->loopLength().value());
    CHECK_EQUAL(3U, rowClip->notes().size());
}

TEST(T027_MusicalTools, OriginalScalesAndDeterministicArpeggiator) {
    // C Major: C(60), D(62), E(64), F(65), G(67), A(69), B(71)
    const Scale cMajor{0, ScalePreset::Major};
    CHECK_TRUE(*isPitchInScale(cMajor, *Pitch::create(60)));
    CHECK_FALSE(*isPitchInScale(cMajor, *Pitch::create(61)));
    CHECK_EQUAL(60, quantizePitchToScale(cMajor, *Pitch::create(61))->value()); // tie-break downward
    CHECK_EQUAL(64, scaleDegreeToPitch(cMajor, 5, 2)->value()); // E4 (octave 5*12 + 4 = 64)
    CHECK_EQUAL(72, scaleDegreeToPitch(cMajor, 5, 7)->value()); // C5 (octave 6*12 = 72)

    // Invalid root rejected.
    CHECK_FALSE(isPitchInScale(Scale{12, ScalePreset::Major}, *Pitch::create(60)).has_value());

    // Arpeggiator: C major triad (60, 64, 67), 2 octaves.
    const std::array<Pitch, 3> triad = {*Pitch::create(64), *Pitch::create(60), *Pitch::create(67)};

    auto up = generateArpSequence(ArpConfig{ArpMode::Up, 2}, triad, 7);
    CHECK_TRUE(up.has_value());
    const std::array<int, 7> expUp = {60, 64, 67, 72, 76, 79, 60};
    for (std::size_t i = 0; i < 7; ++i) {
        CHECK_EQUAL(expUp[i], (*up)[i].value());
    }

    auto down = generateArpSequence(ArpConfig{ArpMode::Down, 1}, triad, 4);
    CHECK_TRUE(down.has_value());
    const std::array<int, 4> expDown = {67, 64, 60, 67};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQUAL(expDown[i], (*down)[i].value());
    }

    auto both = generateArpSequence(ArpConfig{ArpMode::Both, 1}, triad, 6);
    CHECK_TRUE(both.has_value());
    const std::array<int, 6> expBoth = {60, 64, 67, 64, 60, 64};
    for (std::size_t i = 0; i < 6; ++i) {
        CHECK_EQUAL(expBoth[i], (*both)[i].value());
    }

    // Random mode consumes explicit tickets deterministically and rejects shortage.
    const std::array<std::uint32_t, 4> tickets = {2, 0, 1, 2};
    auto rnd = generateArpSequence(ArpConfig{ArpMode::Random, 1}, triad, 4, tickets);
    CHECK_TRUE(rnd.has_value());
    CHECK_EQUAL(67, (*rnd)[0].value());
    CHECK_EQUAL(60, (*rnd)[1].value());
    CHECK_EQUAL(64, (*rnd)[2].value());
    CHECK_EQUAL(67, (*rnd)[3].value());

    auto shortRnd = generateArpSequence(ArpConfig{ArpMode::Random, 1}, triad, 5, tickets);
    CHECK_FALSE(shortRnd.has_value());
    CHECK_EQUAL(static_cast<int>(MusicalToolError::TicketShortage), static_cast<int>(shortRnd.error()));
}

TEST(T027_MusicalTools, BoundaryOverflowAndMultiOctaveArpDeduplication) {
    // Regression: inWrappedHalfOpen must not overflow uint32_t on large loopLength + target + span.
    const std::uint32_t bigLoop = 3000000000U;
    const std::array<AutomationNode, 2> bigNodes = {
        AutomationNode{*TickPosition::create(1000000000U), 111, true},
        AutomationNode{*TickPosition::create(2500000000U), 222, true},
    };
    const auto bigLane = *AutomationLane::create(AutomationParamId::LpfFreq, *TickDuration::create(bigLoop), bigNodes);
    AutomationClipboard bigClipb{
        AutomationParamId::LpfFreq,
        *TickDuration::create(2500000000U),
        {AutomationNode{*TickPosition::create(0), 999, true}}};
    auto pastedBig = pasteAutomationRegion(bigLane, bigClipb, *TickPosition::create(2000000000U));
    CHECK_TRUE(pastedBig.has_value());
    // Wrapped [2.0B, 4.5B) covers [2.0B, 3.0B) U [0, 1.5B), replacing BOTH 1.0B and 2.5B nodes!
    CHECK_EQUAL(1U, pastedBig->after.nodes().size());
    CHECK_EQUAL(2000000000U, pastedBig->after.nodes()[0].position.value());
    CHECK_EQUAL(999, pastedBig->after.nodes()[0].value);

    // Regression: scaleDegreeToPitch must not trigger signed 32-bit overflow UB on INT32_MAX octave.
    auto hugeOct = scaleDegreeToPitch(Scale{0, ScalePreset::Major}, std::numeric_limits<std::int32_t>::max(), 7);
    CHECK_FALSE(hugeOct.has_value());
    CHECK_EQUAL(static_cast<int>(MusicalToolError::PitchOutOfRange), static_cast<int>(hugeOct.error()));

    // Regression: multi-octave Arp with held pitches spanning >= 1 octave must be sorted & deduplicated.
    const std::array<Pitch, 2> octPair = {*Pitch::create(60), *Pitch::create(72)};
    auto arpOct = generateArpSequence(ArpConfig{ArpMode::Up, 2}, octPair, 4);
    CHECK_TRUE(arpOct.has_value());
    const std::array<int, 4> expOct = {60, 72, 84, 60};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQUAL(expOct[i], (*arpOct)[i].value());
    }

    const std::array<Pitch, 2> widePair = {*Pitch::create(60), *Pitch::create(76)};
    auto arpWide = generateArpSequence(ArpConfig{ArpMode::Up, 2}, widePair, 4);
    CHECK_TRUE(arpWide.has_value());
    const std::array<int, 4> expWide = {60, 72, 76, 88};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQUAL(expWide[i], (*arpWide)[i].value());
    }
}
