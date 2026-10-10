// SPDX-License-Identifier: GPL-3.0-or-later
#include "editing.hpp"
#include <array>
#include <memory>
#include <type_traits>
#include "CppUTest/TestHarness.h"

using namespace deluge::core;
namespace {
TickPosition pos(std::uint32_t n) { return *TickPosition::create(n); }
TickDuration dur(std::uint32_t n) { return *TickDuration::create(n); }
ClipId cid(std::uint32_t n = 1) { return *ClipId::create(n); }
Note note(std::uint32_t id = 1, std::uint32_t onset = 0, std::uint32_t length = 12,
          std::int32_t pitch = 60) {
    return *Note::create(*NoteId::create(id), pos(onset), *Pitch::create(pitch),
                         *Velocity::create(90), FiniteGate{dur(length)});
}
Clip clip(std::span<const Note> notes = {}, std::uint32_t loop = 96, std::uint32_t id = 1) {
    return *Clip::create(cid(id), dur(loop), notes);
}
NoteTarget head(const Note& n) { return {n, NotePart::Head, n.onset()}; }
NoteTarget tail(const Note& n, std::uint32_t at) { return {n, NotePart::Tail, pos(at)}; }
auto one(const Clip& c, NoteEdit edit) {
    const std::array edits{edit};
    return editNotes(c, c.id(), edits);
}
template <typename T>
void failed(const T& result, EditFailure reason) {
    CHECK_FALSE(result.has_value());
    if (!result) LONGS_EQUAL(static_cast<int>(reason), static_cast<int>(result.error().failure));
}
template <typename T>
void invalid(const T& result, ValidationError reason) {
    failed(result, EditFailure::InvalidValue);
    if (!result) {
        CHECK(result.error().validation.has_value());
        if (result.error().validation) LONGS_EQUAL(static_cast<int>(reason), static_cast<int>(*result.error().validation));
    }
}
static_assert(!std::is_default_constructible_v<NoteChangeSet>);
static_assert(!std::is_copy_assignable_v<NoteChangeSet>);
template <typename T> constexpr bool exposesAfter = requires(T&& t) { std::forward<T>(t).after(); };
static_assert(exposesAfter<const NoteChangeSet&> && !exposesAfter<NoteChangeSet&&>);
}

TEST_GROUP(NoteEditing) {};
TEST(NoteEditing, Core001EnterHeadToggleDeleteAndRepeatedUndoRedo) {
    const auto empty = clip();
    const auto n = note();
    auto entered = one(empty, EnterNote{n});
    CHECK(entered.has_value());
    CHECK(empty.notes().empty());
    LONGS_EQUAL(1, entered->after().notes().size());
    CHECK(entered->after().notes()[0] == n);
    for (int i = 0; i < 4; ++i) {
        auto undone = entered->undo(entered->after());
        CHECK(undone.has_value()); CHECK(*undone == empty);
        auto redone = entered->redo(*undone);
        CHECK(redone.has_value()); CHECK(*redone == entered->after());
    }
    auto toggled = one(entered->after(), ToggleHead{head(n)});
    auto deleted = one(entered->after(), DeleteNote{head(n)});
    CHECK(toggled.has_value()); CHECK(deleted.has_value());
    CHECK(toggled->after() == empty); CHECK(deleted->after() == empty);
    auto restored = toggled->undo(toggled->after());
    CHECK(restored.has_value()); CHECK(*restored == entered->after());
    auto removedAgain = toggled->redo(*restored);
    CHECK(removedAgain.has_value()); CHECK(*removedAgain == empty);
}
TEST(NoteEditing, Core003TailShortensOneNoteWithoutCreatingOnset) {
    const auto n = note(1, 12, 36);
    const std::array notes{n}; const auto original = clip(notes);
    auto changed = one(original, SetLength{tail(n, 24), dur(12)});
    CHECK(changed.has_value()); LONGS_EQUAL(1, changed->after().notes().size());
    const auto& shortened = changed->after().notes()[0];
    CHECK(shortened.id() == n.id()); CHECK(shortened.onset() == n.onset());
    LONGS_EQUAL(12, std::get<FiniteGate>(shortened.articulation()).duration.value());
    CHECK(original.notes()[0] == n);
    auto undone = changed->undo(changed->after()); CHECK(undone.has_value()); CHECK(*undone == original);
    failed(one(original, ToggleHead{tail(n, 24)}), EditFailure::InvalidTarget);
    failed(one(original, DeleteNote{tail(n, 24)}), EditFailure::InvalidTarget);
}
TEST(NoteEditing, CheckedTargetsRejectMissingStaleAndWrongParts) {
    const auto n = note(1, 12, 24); const std::array notes{n}; const auto c = clip(notes);
    failed(one(c, DeleteNote{head(note(2))}), EditFailure::MissingNote);
    failed(one(c, DeleteNote{head(note(1, 12, 23))}), EditFailure::StaleNote);
    failed(one(c, DeleteNote{{n, NotePart::Head, pos(13)}}), EditFailure::InvalidTarget);
    failed(one(c, SetLength{tail(n, 12), dur(5)}), EditFailure::InvalidTarget);
    failed(one(c, SetLength{tail(n, 36), dur(5)}), EditFailure::InvalidTarget);
    failed(one(c, SetLength{tail(n, 37), dur(5)}), EditFailure::InvalidTarget);
    const std::array<NoteEdit, 1> edit{DeleteNote{head(n)}};
    failed(editNotes(c, cid(2), edit), EditFailure::WrongClip);
    CHECK(c.notes()[0] == n);
}
TEST(NoteEditing, LengthExtensionClampsAtNextSamePitchOnsetNotInputOrder) {
    const auto n = note(1, 12, 6);
    const std::array notes{note(3, 60), n, note(2, 36), note(4, 24, 6, 61)};
    const auto original = clip(notes);
    auto changed = one(original, SetLength{head(n), dur(80)});
    CHECK(changed.has_value());
    LONGS_EQUAL(24, std::get<FiniteGate>(changed->after().notes()[1].articulation()).duration.value());
    CHECK(changed->after().notes()[0] == notes[0]); CHECK(changed->after().notes()[2] == notes[2]);
    auto restored = changed->undo(changed->after()); CHECK(restored.has_value()); CHECK(*restored == original);
}
TEST(NoteEditing, FiniteCrossLoopAndFullLoopRemainFinite) {
    const auto n = note(1, 80, 4); const std::array notes{n}; const auto original = clip(notes);
    auto changed = one(original, SetLength{head(n), dur(192)});
    CHECK(changed.has_value());
    LONGS_EQUAL(192, std::get<FiniteGate>(changed->after().notes()[0].articulation()).duration.value());
    const auto start = note(); const std::array starts{start}; const auto c = clip(starts);
    auto full = one(c, SetLength{head(start), dur(96)});
    CHECK(full.has_value()); CHECK(std::holds_alternative<FiniteGate>(full->after().notes()[0].articulation()));
}
TEST(NoteEditing, ConditionalSustainEntryShorteningAndUndoRetainCondition) {
    const Condition condition = LatchedPercent{*Percent::create(50)};
    const auto n = *Note::create(*NoteId::create(1), pos(0), *Pitch::create(60),
                                *Velocity::create(90), SustainedLoop{}, condition);
    auto entered = one(clip(), EnterNote{n}); CHECK(entered.has_value());
    auto shortened = one(entered->after(), SetLength{tail(n, 48), dur(48)});
    CHECK(shortened.has_value()); CHECK(shortened->after().notes()[0].condition() == condition);
    CHECK(std::holds_alternative<FiniteGate>(shortened->after().notes()[0].articulation()));
    auto restored = shortened->undo(shortened->after()); CHECK(restored.has_value());
    CHECK(restored->notes()[0] == n);
    CHECK(std::holds_alternative<SustainedLoop>(restored->notes()[0].articulation()));
}
TEST(NoteEditing, CollisionOnsetIdentityAndSustainFailuresLeaveInputUntouched) {
    const auto n = note(); const std::array notes{n}; const auto c = clip(notes);
    invalid(one(c, EnterNote{note(1, 24)}), ValidationError::DuplicateNoteId);
    invalid(one(c, EnterNote{note(2)}), ValidationError::DuplicateOnset);
    invalid(one(c, EnterNote{note(2, 96)}), ValidationError::OnsetOutsideLoop);
    const auto sustain = *Note::create(*NoteId::create(2), pos(0), *Pitch::create(60),
                                     *Velocity::create(90), SustainedLoop{});
    const std::array sustainNotes{sustain}; const auto drone = clip(sustainNotes);
    invalid(one(drone, EnterNote{note(3, 12)}), ValidationError::SustainCollision);
    CHECK(c.notes()[0] == n); CHECK(drone.notes()[0] == sustain);
}
TEST(NoteEditing, EndpointOverflowRejectedBeforeClamp) {
    const auto n = note(1, UINT32_MAX - 4, 2);
    const std::array notes{n, note(2, UINT32_MAX - 1, 1)};
    const auto c = clip(notes, UINT32_MAX);
    invalid(one(c, SetLength{head(n), dur(8)}), ValidationError::Overflow);
    CHECK(c.notes()[0] == n);
}
TEST(NoteEditing, UndoAndRedoRejectStaleAndWrongIdentityAtomically) {
    const auto before = clip(); auto change = one(before, EnterNote{note()}); CHECK(change.has_value());
    failed(change->undo(before), EditFailure::StaleClip);
    failed(change->redo(change->after()), EditFailure::StaleClip);
    const auto wrongBefore = clip({}, 96, 2);
    const auto wrongAfter = clip(change->after().notes(), 96, 2);
    failed(change->undo(wrongAfter), EditFailure::WrongClip);
    failed(change->redo(wrongBefore), EditFailure::WrongClip);
    const auto resized = clip(change->after().notes(), 97);
    failed(change->undo(resized), EditFailure::StaleClip);
    const std::array different{note(1, 0, 13)}; const auto stale = clip(different);
    failed(change->undo(stale), EditFailure::StaleClip);
    CHECK(change->before() == before); CHECK(change->after().notes()[0] == note());
    auto undo = change->undo(change->after()); CHECK(undo.has_value()); CHECK(*undo == before);
}
TEST(NoteEditing, MultiEditFailureDoesNotPublishOrAlterUndoState) {
    const auto n = note(); const auto before = clip();
    auto existing = one(before, EnterNote{n}); CHECK(existing.has_value());
    // Fixture-owned history and cursor; core neither borrows nor mutates either.
    const auto& current = existing->after(); const auto* history = &*existing; const int cursor = 1;
    const std::array<NoteEdit, 3> edits{SetLength{head(n), dur(24)}, EnterNote{note(2, 48)}, EnterNote{note(3, 48)}};
    invalid(editNotes(current, cid(), edits), ValidationError::DuplicateOnset);
    CHECK(current.notes()[0] == n); LONGS_EQUAL(1, current.notes().size());
    POINTERS_EQUAL(&*existing, history); LONGS_EQUAL(1, cursor);
    auto undo = history->undo(current); CHECK(undo.has_value()); CHECK(*undo == before);
    auto redo = history->redo(*undo); CHECK(redo.has_value()); CHECK(*redo == current);
    // A later stale target also discards a valid earlier edit.
    const std::array<NoteEdit, 2> staleEdits{SetLength{head(n), dur(24)}, DeleteNote{head(n)}};
    failed(editNotes(current, cid(), staleEdits), EditFailure::StaleNote);
    CHECK(current.notes()[0] == n);
}
TEST(NoteEditing, SequentialTransactionAndOwnedSnapshots) {
    const auto before = clip(); const auto n = note();
    const std::array<NoteEdit, 3> edits{EnterNote{n}, SetLength{head(n), dur(24)}, EnterNote{note(2, 48)}};
    auto change = editNotes(before, cid(), edits); CHECK(change.has_value());
    LONGS_EQUAL(2, change->after().notes().size()); CHECK(before.notes().empty());
    const auto copied = *change;
    CHECK(copied.after() == change->after());
    CHECK(copied.after().notes().data() != change->after().notes().data());
    auto restored = copied.undo(copied.after()); CHECK(restored.has_value()); CHECK(*restored == before);
    const auto empty = editNotes(before, cid(), {}); CHECK(empty.has_value());
    CHECK(empty->before() == empty->after());
}

namespace {
// FIXTURE ONLY: semantic selection, not physical pads/elapsed-time mapping.
// Application shell owns transport and separately delegates audition effects.
enum class Effect { AuditionOn, AuditionOff };
struct RecordingEffects { std::vector<Effect> events; void emit(Effect e) { events.push_back(e); } };
struct SelectionFixture {
    bool running;
    RecordingEffects& sink;
    bool auditioning = false;
    void heldStepSelection() {
        if (!running) { sink.emit(Effect::AuditionOn); auditioning = true; }
    }
    void release() {
        if (auditioning) { sink.emit(Effect::AuditionOff); auditioning = false; }
    }
    void dedicatedAudition() { sink.emit(Effect::AuditionOn); auditioning = true; }
};
}
TEST(NoteEditing, Core012StoppedSelectionDelegatesAuditionRunningEntryDoesNot) {
    for (bool running : {false, true}) {
        RecordingEffects effects; SelectionFixture shell{running, effects};
        shell.heldStepSelection();
        const auto entered = one(clip(), EnterNote{note()}); CHECK(entered.has_value());
        const auto length = one(entered->after(), SetLength{tail(note(), 6), dur(6)});
        CHECK(length.has_value());
        shell.release(); shell.release();
        LONGS_EQUAL(running ? 0 : 2, effects.events.size());
        if (!running) {
            CHECK(effects.events[0] == Effect::AuditionOn); CHECK(effects.events[1] == Effect::AuditionOff);
        }
        effects.events.clear(); shell.dedicatedAudition(); shell.release();
        LONGS_EQUAL(2, effects.events.size());
        CHECK(effects.events[0] == Effect::AuditionOn); CHECK(effects.events[1] == Effect::AuditionOff);
    }
}
