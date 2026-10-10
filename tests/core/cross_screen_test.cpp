// SPDX-License-Identifier: GPL-3.0-or-later
#include "editing.hpp"
#include <array>
#include "CppUTest/TestHarness.h"
using namespace deluge::core;
namespace {
TickPosition pos(std::uint32_t n) { return *TickPosition::create(n); }
TickDuration dur(std::uint32_t n) { return *TickDuration::create(n); }
ClipId cid(unsigned n = 1) { return *ClipId::create(n); }
Pitch pitch() { return *Pitch::create(60); }
Velocity vel(unsigned n = 90) { return *Velocity::create(n); }
NoteId nid(unsigned n) { return *NoteId::create(n); }
Note note(unsigned id, unsigned at, unsigned length = 2, Condition condition = Always{}) {
    return *Note::create(nid(id), pos(at), pitch(), vel(), FiniteGate{dur(length)}, condition);
}
Clip clip(std::span<const Note> notes = {}, unsigned length = 38, unsigned id = 1) {
    return *Clip::create(cid(id), dur(length), notes);
}
CrossScreenScope scope(const Clip& c, unsigned interval = 12) {
    return *CrossScreenScope::disabled(c.id()).activate(c, dur(interval));
}
template<class T> void fails(const T& r, EditFailure f) {
    CHECK_FALSE(r.has_value());
    if (!r) LONGS_EQUAL(static_cast<int>(f), static_cast<int>(r.error().failure));
}
auto plan(const Clip& c, const CrossScreenScope& s, unsigned at, RepeatedEdit edit) {
    return planRepeatedEdit(c, c, s, pos(at), pitch(), edit);
}
}
TEST_GROUP(CrossScreen) {};
TEST(CrossScreen, CaptureIsOwnedClipKeyedAndLaterZoomDoesNotRewrite) {
    const auto a = clip(); const auto b = clip({}, 48, 2);
    const auto sa = scope(a); const auto sb = scope(b, 8);
    const auto laterZoom = sa.activate(a, dur(6)); CHECK(laterZoom.has_value()); CHECK(*laterZoom == sa);
    const auto scrollZoom = sa.activate(a, dur(100)); CHECK(scrollZoom.has_value()); CHECK(*scrollZoom == sa);
    LONGS_EQUAL(12, std::get<Enabled>(sa.capture()).interval.value());
    LONGS_EQUAL(8, std::get<Enabled>(sb.capture()).interval.value());
    fails(sa.activate(b, dur(4)), EditFailure::WrongClip);
    fails(sa.normalize(b), EditFailure::WrongClip);
    fails(correspondingPositions(b, sa, pos(1)), EditFailure::WrongClip);
    fails(plan(b, sa, 1, RepeatDelete{}), EditFailure::WrongClip);
    CHECK(sa == scope(a)); CHECK(sb == scope(b, 8));
    const std::array aIds{nid(1), nid(2), nid(3)};
    auto aPlan = plan(a, sa, 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, aIds});
    CHECK(aPlan.has_value()); LONGS_EQUAL(3, aPlan->after().notes().size());
    CHECK(b.notes().empty()); CHECK(sb == scope(b, 8));
    const std::array bIds{nid(1), nid(2), nid(3), nid(4), nid(5), nid(6)};
    auto bPlan = plan(b, sb, 9, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, bIds});
    CHECK(bPlan.has_value()); LONGS_EQUAL(6, bPlan->after().notes().size());
    CHECK(a.notes().empty()); CHECK(aPlan->after().notes()[0].onset() == pos(5));
    CHECK(sa.deactivate().clipId() == a.id()); CHECK(sb == scope(b, 8));
}
TEST(CrossScreen, DisableReactivateAndResizeNormalization) {
    const auto c = clip(); const auto captured = scope(c);
    const auto off = captured.deactivate(); CHECK(std::holds_alternative<Disabled>(off.capture()));
    const auto recaptured = off.activate(c, dur(6)); CHECK(recaptured.has_value());
    LONGS_EQUAL(6, std::get<Enabled>(recaptured->capture()).interval.value());
    CHECK(std::holds_alternative<Disabled>(scope(c, 38).capture()));
    CHECK(std::holds_alternative<Disabled>(scope(c, 39).capture()));
    const auto retained = captured.normalize(clip({}, 13)); CHECK(retained.has_value()); CHECK(*retained == captured);
    const auto equal = captured.normalize(clip({}, 12)); CHECK(equal.has_value());
    CHECK(std::holds_alternative<Disabled>(equal->capture()));
    auto activationAfterResize = captured.activate(clip({}, 12), dur(4));
    CHECK(activationAfterResize.has_value());
    CHECK(std::holds_alternative<Disabled>(activationAfterResize->capture()));
    const auto shortClip = clip({}, 11); const auto shorter = captured.normalize(shortClip);
    CHECK(shorter.has_value()); CHECK(std::holds_alternative<Disabled>(shorter->capture()));
    fails(plan(shortClip, captured, 1, RepeatDelete{}), EditFailure::InvalidValue);
}
TEST(CrossScreen, HiddenModuloPositionsAscendingNoTrailingCopy) {
    const auto c = clip(); const auto s = scope(c);
    const auto p = correspondingPositions(c, s, pos(29)); CHECK(p.has_value());
    LONGS_EQUAL(3, p->size()); LONGS_EQUAL(5, (*p)[0].value());
    LONGS_EQUAL(17, (*p)[1].value()); LONGS_EQUAL(29, (*p)[2].value());
    const auto partial = correspondingPositions(c, s, pos(25)); CHECK(partial.has_value());
    LONGS_EQUAL(4, partial->size()); LONGS_EQUAL(37, partial->back().value());
    const auto disabled = correspondingPositions(c, s.deactivate(), pos(29)); CHECK(disabled.has_value());
    LONGS_EQUAL(1, disabled->size()); LONGS_EQUAL(29, disabled->front().value());
    fails(correspondingPositions(c, s, pos(38)), EditFailure::InvalidTarget);
    // 64-bit stepping avoids wrap even at the tick boundary.
    const auto huge = clip({}, UINT32_MAX); const auto hs = scope(huge, UINT32_MAX - 1);
    const auto hp = correspondingPositions(huge, hs, pos(UINT32_MAX - 1)); CHECK(hp.has_value());
    LONGS_EQUAL(2, hp->size()); LONGS_EQUAL(UINT32_MAX - 1, hp->back().value());
}
TEST(CrossScreen, ExplicitCreationIdsOneApplyUndoRedoForEveryMember) {
    const auto c = clip(); const auto s = scope(c);
    const std::array ids{nid(7), nid(9), nid(11)};
    const Condition condition = LatchedPercent{*Percent::create(70)};
    auto p = plan(c, s, 29, RepeatCreate{vel(81), FiniteGate{dur(38)}, condition, ids});
    CHECK(p.has_value()); CHECK(c.notes().empty());
    auto applied = p->redo(c); CHECK(applied.has_value()); LONGS_EQUAL(3, applied->notes().size());
    for (unsigned i = 0; i < 3; ++i) {
        const auto& n = applied->notes()[i]; CHECK(n.id() == ids[i]);
        LONGS_EQUAL(5 + i * 12, n.onset().value()); CHECK(n.velocity() == vel(81));
        CHECK(n.condition() == condition); CHECK(std::holds_alternative<FiniteGate>(n.articulation()));
        LONGS_EQUAL(38, std::get<FiniteGate>(n.articulation()).duration.value());
    }
    auto undone = p->undo(*applied); CHECK(undone.has_value()); CHECK(*undone == c);
    auto redone = p->redo(*undone); CHECK(redone.has_value()); CHECK(*redone == *applied);
    auto del = plan(*applied, s, 17, RepeatDelete{}); CHECK(del.has_value()); CHECK(del->after().notes().empty());
    auto restored = del->undo(del->after()); CHECK(restored.has_value()); CHECK(*restored == *applied);
}
TEST(CrossScreen, MissingCorrespondentsRemainAbsentPropertiesRetainOtherValues) {
    const Condition fresh = FreshPercent{*Percent::create(25)};
    const Condition iteration = *Iteration::create(2, 3);
    const std::array notes{note(1, 5, 3, fresh), note(2, 29, 4, iteration), note(3, 8)};
    const auto c = clip(notes); const auto s = scope(c);
    auto velocity = plan(c, s, 17, RepeatVelocity{vel(42)}); CHECK(velocity.has_value());
    LONGS_EQUAL(3, velocity->after().notes().size());
    for (unsigned i = 0; i < 2; ++i) {
        const auto& n = velocity->after().notes()[i]; CHECK(n.velocity() == vel(42));
        CHECK(n.id() == notes[i].id()); CHECK(n.onset() == notes[i].onset());
        CHECK(n.articulation() == notes[i].articulation()); CHECK(n.condition() == notes[i].condition());
    }
    CHECK(velocity->after().notes()[2] == notes[2]);
    for (const Condition condition : {Condition{Always{}}, Condition{fresh},
             Condition{LatchedPercent{*Percent::create(50)}}, Condition{iteration}}) {
        auto changed = plan(c, s, 17, RepeatCondition{condition}); CHECK(changed.has_value());
        for (unsigned i = 0; i < 2; ++i) {
            const auto& n = changed->after().notes()[i]; CHECK(n.condition() == condition);
            CHECK(n.velocity() == notes[i].velocity()); CHECK(n.articulation() == notes[i].articulation());
            CHECK(n.id() == notes[i].id()); CHECK(n.onset() == notes[i].onset());
        }
        CHECK(changed->after().notes()[2] == notes[2]);
    }
    auto length = plan(c, s, 17, RepeatLength{dur(1)}); CHECK(length.has_value());
    for (unsigned i = 0; i < 2; ++i) {
        const auto& n = length->after().notes()[i]; LONGS_EQUAL(1, std::get<FiniteGate>(n.articulation()).duration.value());
        CHECK(n.condition() == notes[i].condition()); CHECK(n.velocity() == notes[i].velocity());
    }
    auto deleted = plan(c, s, 17, RepeatDelete{}); CHECK(deleted.has_value());
    LONGS_EQUAL(1, deleted->after().notes().size()); CHECK(deleted->after().notes()[0] == notes[2]);
    const auto empty = clip(); auto missing = plan(empty, scope(empty), 5, RepeatLength{dur(2)});
    CHECK(missing.has_value()); CHECK(missing->after() == empty);
}
TEST(CrossScreen, SamePositionOtherPitchesRemainUntouchedForEveryPropertyAndDeletion) {
    const auto otherPitch = *Pitch::create(61);
    const Condition otherCondition = LatchedPercent{*Percent::create(50)};
    const std::array others{
        *Note::create(nid(11), pos(5), otherPitch, vel(81), FiniteGate{dur(3)}, otherCondition),
        *Note::create(nid(12), pos(17), otherPitch, vel(81), FiniteGate{dur(3)}, otherCondition),
        *Note::create(nid(13), pos(29), otherPitch, vel(81), FiniteGate{dur(3)}, otherCondition)};
    const std::array notes{others[0], note(1, 5), others[1], note(2, 17), others[2], note(3, 29)};
    const auto c = clip(notes); const auto captured = scope(c);
    const std::array<RepeatedEdit, 4> edits{RepeatDelete{}, RepeatLength{dur(1)},
        RepeatVelocity{vel(42)}, RepeatCondition{FreshPercent{*Percent::create(25)}}};
    for (const auto& edit : edits) {
        auto result = plan(c, captured, 17, edit); CHECK(result.has_value());
        if (!result) continue;
        LONGS_EQUAL(std::holds_alternative<RepeatDelete>(edit) ? 3 : 6, result->after().notes().size());
        for (const auto& other : others) {
            bool found = false;
            for (const auto& retained : result->after().notes()) {
                if (retained.id() == other.id()) { found = true; CHECK(retained == other); }
            }
            CHECK(found);
        }
        auto restored = result->undo(result->after()); CHECK(restored.has_value());
        if (restored) CHECK(*restored == c);
    }
    CHECK(c == clip(notes));
}
TEST(CrossScreen, RepeatedLengthReusesNextOnsetClamp) {
    const std::array notes{note(1, 5), note(2, 17), note(3, 29), note(4, 33)};
    const auto c = clip(notes); auto p = plan(c, scope(c), 17, RepeatLength{dur(20)});
    CHECK(p.has_value());
    LONGS_EQUAL(12, std::get<FiniteGate>(p->after().notes()[0].articulation()).duration.value());
    LONGS_EQUAL(12, std::get<FiniteGate>(p->after().notes()[1].articulation()).duration.value());
    LONGS_EQUAL(4, std::get<FiniteGate>(p->after().notes()[2].articulation()).duration.value());
    CHECK(p->after().notes()[3] == notes[3]);
}
TEST(CrossScreen, CreationCollisionIdentityCountAndLaterOverflowRejectWholePlan) {
    const std::array notes{note(1, 17)}; const auto c = clip(notes); const auto s = scope(c);
    const std::array ids{nid(2), nid(3), nid(4)};
    auto collision = plan(c, s, 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, ids});
    fails(collision, EditFailure::InvalidValue);
    CHECK(collision.error().validation == ValidationError::DuplicateOnset); CHECK(c.notes()[0] == notes[0]);
    const auto empty = clip(); const std::array duplicate{nid(2), nid(2), nid(3)};
    auto dup = plan(empty, scope(empty), 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, duplicate});
    fails(dup, EditFailure::InvalidValue); CHECK(dup.error().validation == ValidationError::DuplicateNoteId);
    const std::array tooFew{nid(2)};
    fails(plan(empty, scope(empty), 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, tooFew}), EditFailure::InvalidValue);
    const std::array existingId{nid(2), nid(1), nid(4)};
    auto idCollision = plan(c, s, 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, existingId});
    fails(idCollision, EditFailure::InvalidValue); CHECK(idCollision.error().validation == ValidationError::DuplicateNoteId);
    // First generated note validates, second overflows: no partial plan escapes.
    const std::array twoIds{nid(1), nid(2)}; const auto huge = clip({}, UINT32_MAX);
    auto overflow = plan(huge, scope(huge, UINT32_MAX - 1), UINT32_MAX - 1,
                         RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, twoIds});
    fails(overflow, EditFailure::InvalidValue); CHECK(overflow.error().validation == ValidationError::Overflow);
    CHECK(huge.notes().empty()); CHECK(empty.notes().empty());
}
TEST(CrossScreen, LaterPropertyOverflowDiscardsEarlierValidMember) {
    const std::array notes{note(1, 0, 1), note(2, UINT32_MAX - 1, 1)};
    const auto c = clip(notes, UINT32_MAX); const auto s = scope(c, UINT32_MAX - 1);
    auto p = plan(c, s, 0, RepeatLength{dur(2)}); fails(p, EditFailure::InvalidValue);
    CHECK(p.error().validation == ValidationError::Overflow); CHECK(c.notes()[0] == notes[0]); CHECK(c.notes()[1] == notes[1]);
}
TEST(CrossScreen, StalePlanApplyRedoAndReplanRejectInsteadOfRebinding) {
    const auto c = clip(); const auto s = scope(c); const std::array ids{nid(1), nid(2), nid(3)};
    auto p = plan(c, s, 29, RepeatCreate{vel(), FiniteGate{dur(2)}, Always{}, ids}); CHECK(p.has_value());
    const std::array added{note(10, 8)}; const auto later = clip(added);
    fails(p->redo(later), EditFailure::StaleClip);
    fails(planRepeatedEdit(later, c, s, pos(29), pitch(), RepeatDelete{}), EditFailure::StaleClip);
    fails(planRepeatedEdit(clip({}, 38, 2), c, s, pos(29), pitch(), RepeatDelete{}), EditFailure::WrongClip);
    fails(p->redo(clip({}, 38, 2)), EditFailure::WrongClip);
    fails(p->redo(clip({}, 39)), EditFailure::StaleClip);
    auto applied = p->redo(c); CHECK(applied.has_value());
    auto properties = plan(*applied, s, 29, RepeatVelocity{vel(42)}); CHECK(properties.has_value());
    auto laterProperties = plan(*applied, s, 29, RepeatCondition{FreshPercent{*Percent::create(50)}});
    CHECK(laterProperties.has_value());
    fails(properties->redo(laterProperties->after()), EditFailure::StaleClip);
    fails(planRepeatedEdit(laterProperties->after(), *applied, s, pos(29), pitch(), RepeatLength{dur(1)}),
          EditFailure::StaleClip);
    fails(p->undo(laterProperties->after()), EditFailure::StaleClip);
    auto undo = p->undo(*applied); CHECK(undo.has_value());
    fails(p->redo(later), EditFailure::StaleClip); CHECK(later.notes()[0] == added[0]);
    auto fresh = planRepeatedEdit(later, later, s, pos(29), pitch(), RepeatDelete{});
    CHECK(fresh.has_value()); CHECK(fresh->after() == later);
}
TEST(CrossScreen, SustainRepetitionExplicitlyUnsupportedDisabledRetainsSustain) {
    const auto empty = clip(); const auto s = scope(empty); const std::array ids{nid(1), nid(2), nid(3), nid(4)};
    fails(plan(empty, s, 0, RepeatCreate{vel(), SustainedLoop{}, Always{}, ids}), EditFailure::UnsupportedRepetition);
    const auto drone = *Note::create(nid(1), pos(0), pitch(), vel(), SustainedLoop{}, *Iteration::create(2, 3));
    const std::array notes{drone}; const auto c = clip(notes);
    fails(plan(c, s, 0, RepeatLength{dur(12)}), EditFailure::UnsupportedRepetition);
    fails(plan(c, s, 0, RepeatVelocity{vel(40)}), EditFailure::UnsupportedRepetition);
    fails(plan(c, s, 0, RepeatCondition{Always{}}), EditFailure::UnsupportedRepetition);
    fails(plan(c, s, 0, RepeatDelete{}), EditFailure::UnsupportedRepetition);
    auto velocity = plan(c, s.deactivate(), 0, RepeatVelocity{vel(40)}); CHECK(velocity.has_value());
    CHECK(std::holds_alternative<SustainedLoop>(velocity->after().notes()[0].articulation()));
    CHECK(velocity->after().notes()[0].condition() == drone.condition());
    auto length = plan(c, s.deactivate(), 0, RepeatLength{dur(38)}); CHECK(length.has_value());
    CHECK(std::holds_alternative<FiniteGate>(length->after().notes()[0].articulation()));
    auto undo = length->undo(length->after()); CHECK(undo.has_value()); CHECK(*undo == c);
    const std::array single{nid(1)};
    auto entered = plan(empty, s.deactivate(), 0, RepeatCreate{vel(), SustainedLoop{}, drone.condition(), single});
    CHECK(entered.has_value()); CHECK(entered->after().notes()[0] == drone);
}
