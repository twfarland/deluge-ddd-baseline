// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "performance_fixture.hpp"
#include "editing.hpp"
#include "handoff.hpp"
#include <optional>
#include <cstdio>
#include <new>
#include "CppUTest/TestHarness.h"
#include "CppUTest/CommandLineTestRunner.h"
using namespace performance_fixture;
namespace ao = allocation_observer;
namespace {
constexpr SchedulingLimits limits{100, 100, 100};
Condition fresh() { return FreshPercent{*Percent::create(50)}; }
bool equal(const ClipPlayer& a, const ClipPlayer& b) { return a.snapshot() == b.snapshot() && a.state() == b.state(); }
bool equal(const ScheduledBatch& a, const ScheduledBatch& b) { return a.events == b.events && a.ticketsConsumed == b.ticketsConsumed; }
bool equal(const NoteChangeSet& a, const NoteChangeSet& b) { return a.before() == b.before() && a.after() == b.after(); }
bool equal(const ConditionEvaluation& a, const ConditionEvaluation& b) { return a.passed == b.passed && a.history == b.history && a.ticketsConsumed == b.ticketsConsumed; }
bool equal(const PublishedClip& a, const PublishedClip& b) { return equal(a.player,b.player) && a.releases == b.releases; }
bool equal(const PreparedPlayback& a, const PreparedPlayback& b) {
    // Public reconstruction is specific to this legal selected fixture, disarmed.
    auto p = player(a.beforeSnapshot());
    const std::array<int,8> tickets{0,0,0,0,0,0,0,0};
    auto initial = p.schedule(tick(0),tick(2),tickets);
    if (!initial) return false;
    auto ar = adoptPreparedPlayback(p,a), br = adoptPreparedPlayback(p,b);
    return a.beforeSnapshot() == b.beforeSnapshot() && a.beforeState() == b.beforeState() && equal(a.batch(), b.batch()) &&
        ar && br && equal(*ar,*br);
}
template<class T> bool equal(const T& a, const T& b) { return a == b; }
template<class T, class E> bool equal(const std::expected<T,E>& a, const std::expected<T,E>& b) {
    return a.has_value() && b.has_value() && equal(*a,*b);
}
struct Fixture {
    std::vector<Note> notes{note(1,0,6,60,fresh()), drone(), note(3,4,3,65,fresh())};
    Clip authored = clip(notes);
    std::vector<NoteEdit> edits{SetVelocity{{notes[0], NotePart::Head, *TickPosition::create(0)}, *Velocity::create(80)}};
    NoteChangeSet history = [&] {
        const std::array<NoteEdit,1> deletion{DeleteNote{{notes[0],NotePart::Head,*TickPosition::create(0)}}};
        return *editNotes(authored,authored.id(),deletion);
    }();
    ClipPlayer current = player(authored);
    std::vector<int> tickets{0, 0, 0, 0, 0, 0, 0, 0};
    std::size_t offset = 1;
    CrossScreenScope scope = *CrossScreenScope::disabled(authored.id()).activate(authored, *TickDuration::create(4));
    RepeatedEdit repeated = RepeatVelocity{*Velocity::create(75)};
    std::vector<ConditionOnset> onsets{{*Pitch::create(60), *NoteId::create(1), fresh()}, {*Pitch::create(65), *NoteId::create(3), LatchedPercent{*Percent::create(50)}}};
    ConditionHistory conditionHistory{};
    std::optional<PreparedPlayback> plan;
    Fixture() {
        auto initial = current.schedule(tick(0), tick(2), tickets);
        if (!initial || initial->events.size() != 2 || initial->ticketsConsumed != 1) std::abort();
        conditionHistory = current.state().history;
        plan.emplace(*prepareBoundedPlayback(current,tick(2),tick(13),script(),limits));
    }
    std::span<const int> script() const { return std::span<const int>(tickets).subspan(offset); }
};
// Every inspection/copy is disarmed. This includes the plan's otherwise-private
// replacement via the public checked adoption API, not a private-state hook.
struct Inputs {
    std::vector<Note> notes;
    Clip authored;
    Note expected; NotePart part; TickPosition at; Velocity velocity;
    Clip historyBefore, historyAfter, snapshot;
    PlaybackState runtime;
    std::vector<int> tickets; std::size_t offset;
    CrossScreenScope scope; Velocity repeatedVelocity;
    std::vector<ConditionOnset> onsets; ConditionHistory conditionHistory;
    Clip planBefore; PlaybackState planState; ScheduledBatch planBatch;
    ClipPlayer planReplacement;
    std::size_t editCount, editAlternative, repeatAlternative;
    explicit Inputs(const Fixture& f) : Inputs(f, f.current) {}
    Inputs(const Fixture& f, const ClipPlayer& beforePlayer) : notes(f.notes), authored(f.authored),
        expected(std::get<SetVelocity>(f.edits[0]).target.expected), part(std::get<SetVelocity>(f.edits[0]).target.part),
        at(std::get<SetVelocity>(f.edits[0]).target.at), velocity(std::get<SetVelocity>(f.edits[0]).velocity),
        historyBefore(f.history.before()), historyAfter(f.history.after()), snapshot(f.current.snapshot()), runtime(f.current.state()),
        tickets(f.tickets), offset(f.offset), scope(f.scope), repeatedVelocity(std::get<RepeatVelocity>(f.repeated).velocity),
        onsets(f.onsets), conditionHistory(f.conditionHistory), planBefore(f.plan->beforeSnapshot()), planState(f.plan->beforeState()),
        planBatch(f.plan->batch()), planReplacement(*adoptPreparedPlayback(beforePlayer,*f.plan)),
        editCount(f.edits.size()), editAlternative(f.edits[0].index()), repeatAlternative(f.repeated.index()) {}
    bool same(const Inputs& b, bool runtimeToo = true) const {
        bool onsetEqual = onsets.size() == b.onsets.size();
        for (std::size_t i=0; onsetEqual && i<onsets.size(); ++i)
            onsetEqual = onsets[i].lane == b.onsets[i].lane && onsets[i].note == b.onsets[i].note && onsets[i].condition == b.onsets[i].condition;
        return editCount == b.editCount && editAlternative == b.editAlternative && repeatAlternative == b.repeatAlternative && notes == b.notes && authored == b.authored && expected == b.expected && part == b.part && at == b.at && velocity == b.velocity &&
            historyBefore == b.historyBefore && historyAfter == b.historyAfter && snapshot == b.snapshot && (!runtimeToo || runtime == b.runtime) &&
            tickets == b.tickets && offset == b.offset && scope == b.scope && repeatedVelocity == b.repeatedVelocity && onsetEqual &&
            conditionHistory == b.conditionHistory && planBefore == b.planBefore && planState == b.planState && equal(planBatch,b.planBatch) && equal(planReplacement,b.planReplacement);
    }
};
}
TEST_GROUP(Allocation) {};
TEST(Allocation, ObserverIsRealAndUnwinds) {
    auto baseline = ao::live;
    void* p = nullptr;
    { ao::Scope scope; p = ::operator new(17); }
    CHECK_EQUAL(1,ao::observed); CHECK_EQUAL(baseline+1,ao::live); ::operator delete(p);
    bool threw = false;
    try { ao::Scope scope(1); p = ::operator new(17); } catch (const std::bad_alloc&) { threw = true; }
    CHECK(threw); CHECK(ao::hit); CHECK(!ao::armed); CHECK_EQUAL(baseline,ao::live);
    { ao::Scope scope; p = ::operator new[](19, std::align_val_t{64}); }
    CHECK_EQUAL(1,ao::observed); CHECK(reinterpret_cast<std::uintptr_t>(p)%64 == 0);
    ::operator delete[](p,std::align_val_t{64}); CHECK_EQUAL(baseline,ao::live);
}
namespace {
bool meaningful(const Clip& c) { return !c.notes().empty(); }
bool meaningful(const ClipPlayer& p) { auto snapshot = p.snapshot(); return !snapshot.notes().empty() && !p.state().nextOnsets.empty(); }
bool meaningful(const NoteChangeSet& c) { return c.before() != c.after(); }
bool meaningful(const ConditionEvaluation& c) { return !c.passed.empty() && c.ticketsConsumed > 0; }
bool meaningful(const std::vector<TimedEvent>& events) { return !events.empty(); }
bool meaningful(const ScheduledBatch& b) { return !b.events.empty() && b.ticketsConsumed > 0; }
bool meaningful(const PreparedPlayback& p) { return meaningful(p.batch()) && !p.beforeState().sounding.empty(); }
bool meaningful(const PublishedClip& p) { return !p.releases.empty() && meaningful(p.player); }
bool meaningful(const PlaybackState& s) { return !s.sounding.empty() && !s.nextOnsets.empty() && s.history[9].has_value(); }
template<class Call> std::size_t runSweep(Call call, bool mutates) {
    using Result = decltype(call(std::declval<Fixture&>()));
    Fixture control;
    Inputs before(control);
    std::optional<Result> result;
    { ao::Scope scope; result.emplace(call(control)); }
    const auto m = ao::observed;
    CHECK(m > 0); CHECK(!ao::hit); CHECK(result->has_value()); CHECK(meaningful(**result));
    Fixture originalFixture;
    auto inspectAfter = [&](Fixture& f) { return Inputs(f, originalFixture.current); };
    Inputs controlAfter = inspectAfter(control);
    CHECK(before.same(controlAfter,!mutates));
    for (std::size_t ordinal=1; ordinal<=m; ++ordinal) {
        Fixture f; Inputs original(f);
        auto baseline = ao::live;
        std::optional<Result> failed;
        bool threw = false;
        try { ao::Scope scope(ordinal); failed.emplace(call(f)); }
        catch (const std::bad_alloc&) { threw = true; }
        CHECK(threw); CHECK(ao::hit); CHECK_EQUAL(ordinal,ao::observed); CHECK(!ao::armed); CHECK(!failed);
        CHECK_EQUAL(baseline,ao::live);
        CHECK(original.same(Inputs(f)));
        // Immediate disarmed retry on the same preserved inputs, not a new player.
        auto retry = call(f);
        CHECK(equal(retry,*result)); CHECK(controlAfter.same(inspectAfter(f)));
    }
    Fixture sentinel; std::optional<Result> success;
    { ao::Scope scope(m+1); success.emplace(call(sentinel)); }
    CHECK(!ao::hit); CHECK_EQUAL(m,ao::observed); CHECK(success->has_value());
    CHECK(equal(*success,*result)); CHECK(controlAfter.same(inspectAfter(sentinel)));
    return m;
}
template<class Call> void sweep(const char* name, Call call, bool mutates = false) {
    auto baseline = ao::live;
    auto m = runSweep(call, mutates);
    // Also destroy successful controls, sentinel results and all fixture ownership.
    CHECK_EQUAL(baseline,ao::live);
    std::printf("\nALLOCATION_SWEEP {\"operation\":\"%s\",\"allocations\":%zu,\"failures\":%zu,\"unchanged\":true,\"balanced\":true,\"sentinel\":true}\n",name,m,m);
}
}
TEST(Allocation, SelectedOwningCalls) {
    sweep("clip-create",[](Fixture& f){ return Clip::create(f.authored.id(),f.authored.loopLength(),f.notes); });
    sweep("edit-notes",[](Fixture& f){ return editNotes(f.authored,f.authored.id(),f.edits); });
    sweep("undo",[](Fixture& f){ return f.history.undo(f.history.after()); });
    sweep("redo",[](Fixture& f){ return f.history.redo(f.history.before()); });
    sweep("repeat-plan",[](Fixture& f){ return planRepeatedEdit(f.authored,f.authored,f.scope,*TickPosition::create(0),*Pitch::create(60),f.repeated); });
    sweep("conditions",[](Fixture& f){ return evaluateConditions(f.onsets,tick(2),0,f.conditionHistory,f.script()); });
    sweep("activate",[](Fixture& f){ return ClipPlayer::activate(f.authored,activation(2),tick(2)); });
    sweep("schedule",[](Fixture& f){ return f.current.schedule(tick(2),tick(13),f.script()); },true);
    sweep("bounded-schedule",[](Fixture& f){ return f.current.scheduleBounded(tick(2),tick(13),f.script(),limits); },true);
    sweep("stop",[](Fixture& f){ return f.current.stop(tick(2)); },true);
    sweep("restart",[](Fixture& f){ return f.current.restart(tick(2),activation(2)); },true);
    sweep("publish",[](Fixture& f){ return publishClip(f.current,f.authored,f.history.after(),tick(2)); });
    sweep("prepare",[](Fixture& f){ return prepareBoundedPlayback(f.current,tick(2),tick(13),f.script(),limits); });
    sweep("prepared-copy",[](Fixture& f){ return std::expected<PreparedPlayback,PlaybackError>(*f.plan); });
    sweep("adopt",[](Fixture& f){ return adoptPreparedPlayback(f.current,*f.plan); });
    sweep("snapshot",[](Fixture& f){ return std::expected<Clip,PlaybackError>(f.current.snapshot()); });
    sweep("state",[](Fixture& f){ return std::expected<PlaybackState,PlaybackError>(f.current.state()); });
    sweep("batch",[](Fixture& f){ return std::expected<ScheduledBatch,PlaybackError>(f.plan->batch()); });
}
int main(int argc, char** argv) { return CommandLineTestRunner::RunAllTests(argc,argv); }
