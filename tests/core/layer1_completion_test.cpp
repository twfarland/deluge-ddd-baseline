// SPDX-License-Identifier: GPL-3.0-or-later
#include "multiply.hpp"
#include "parameter_scope.hpp"
#include "performance.hpp"
#include "project_codec.hpp"
#include "recording.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;

namespace {

TickPosition pos(std::uint32_t v) { return *TickPosition::create(v); }
TickDuration dur(std::uint32_t v) { return *TickDuration::create(v); }
AbsoluteTick tick(std::uint64_t v) { return *AbsoluteTick::create(v); }
Pitch pitch(std::int32_t v) { return *Pitch::create(v); }
Velocity vel(std::uint8_t v) { return *Velocity::create(v); }
NoteId nid(std::uint32_t v) { return *NoteId::create(v); }
ClipId cid(std::uint32_t v) { return *ClipId::create(v); }
TrackId tid(std::uint32_t v) { return *TrackId::create(v); }
DrumRowId rid(std::uint32_t v) { return *DrumRowId::create(v); }
SectionId sid(std::uint8_t v) { return *SectionId::create(v); }
ParameterId pid(std::uint16_t v) { return *ParameterId::create(v); }

struct TracePoint {
    std::uint64_t t;
    EventKind kind;
    std::int32_t p;
    std::uint8_t v;
    bool operator==(const TracePoint&) const = default;
};

std::vector<TracePoint> runTrace(const Clip& clip, std::uint64_t endTick) {
    auto player = *ClipPlayer::activate(clip, *ActivationId::create(1), tick(0));
    auto batch = player.schedule(tick(0), tick(endTick), {});
    CHECK(batch.has_value());
    std::vector<TracePoint> out;
    for (const auto& e : batch->events) {
        out.push_back(TracePoint{e.tick.value(), e.kind, e.pitch.value(), e.velocity.value()});
    }
    return out;
}

} // namespace

TEST_GROUP(T030MultiplyClip) {};

TEST(T030MultiplyClip, FactorOneIsIdentityEvenForConditionalSustains) {
    const auto iter = *Iteration::create(2, 3);
    const auto sustain = *Note::create(nid(1), pos(0),  pitch(60), vel(100), SustainedLoop{}, iter);
    const auto clip = *Clip::create(cid(1), dur(16), std::array{sustain});
    const auto scope = *CrossScreenScope::disabled(cid(1)).activate(clip, dur(8));

    auto req = requiredNewNoteIdsForMultiply(clip, 1);
    CHECK(req.has_value());
    CHECK_EQUAL(0, *req);

    auto cs = multiplyClip(clip, scope, 1, {});
    CHECK(cs.has_value());
    CHECK(cs->before == clip);
    CHECK(cs->after == clip);
    CHECK(cs->scopeAfter == scope);
    CHECK_EQUAL(0, cs->noteIdsConsumed);
}

TEST(T030MultiplyClip, ExhaustiveFiniteNOfMCongruenceTraceEquivalence) {
    // Verify all 35 (N, M) pairs across multiplication factors k = 2, 3, 4.
    for (std::uint32_t m = 2; m <= 8; ++m) {
        for (std::uint32_t n = 1; n <= m; ++n) {
            const auto iter = *Iteration::create(n, m);
            const auto note = *Note::create(nid(1), pos(2),  pitch(64), vel(90), FiniteGate{dur(3)}, iter);
            const auto clip = *Clip::create(cid(1), dur(8), std::array{note});
            const auto scope = CrossScreenScope::disabled(cid(1));
            const auto origTrace = runTrace(clip, 8ULL * 24ULL);

            for (std::uint32_t k = 2; k <= 4; ++k) {
                auto needed = requiredNewNoteIdsForMultiply(clip, k);
                CHECK(needed.has_value());
                std::vector<NoteId> ids;
                for (std::size_t i = 0; i < *needed; ++i) {
                    ids.push_back(nid(static_cast<std::uint32_t>(100 + i)));
                }
                auto cs = multiplyClip(clip, scope, k, ids);
                CHECK(cs.has_value());
                CHECK_EQUAL(8U * k, cs->after.loopLength().value());
                CHECK_EQUAL(*needed, cs->noteIdsConsumed);

                const auto multTrace = runTrace(cs->after, 8ULL * 24ULL);
                CHECK(multTrace == origTrace);

                auto undone = cs->undo(cs->after, cs->scopeAfter);
                CHECK(undone.has_value());
                CHECK(undone->first == clip);
                auto redone = cs->redo(undone->first, undone->second);
                CHECK(redone.has_value());
                CHECK(redone->first == cs->after);
            }
        }
    }
}

TEST(T030MultiplyClip, SpecificP009GoldenExamplesAndP009SSustainRules) {
    // Double 2of4 -> only copy 1 with 1of2.
    {
        const auto n = *Note::create(nid(1), pos(1),  pitch(60), vel(80), FiniteGate{dur(2)}, *Iteration::create(2, 4));
        const auto c = *Clip::create(cid(1), dur(8), std::array{n});
        auto cs = multiplyClip(c, CrossScreenScope::disabled(cid(1)), 2, {});
        CHECK(cs.has_value());
        CHECK_EQUAL(1, cs->after.notes().size());
        CHECK_EQUAL(9, cs->after.notes()[0].onset().value());
        CHECK(cs->after.notes()[0].condition() == Condition{*Iteration::create(1, 2)});
    }
    // Double 2of3 -> copy 0 with 3of3 and copy 1 with 1of3.
    {
        const auto n = *Note::create(nid(1), pos(1),  pitch(60), vel(80), FiniteGate{dur(2)}, *Iteration::create(2, 3));
        const auto c = *Clip::create(cid(1), dur(8), std::array{n});
        const std::array ids{nid(2)};
        auto cs = multiplyClip(c, CrossScreenScope::disabled(cid(1)), 2, ids);
        CHECK(cs.has_value());
        CHECK_EQUAL(2, cs->after.notes().size());
        CHECK_EQUAL(1, cs->after.notes()[0].onset().value());
        CHECK(cs->after.notes()[0].condition() == Condition{*Iteration::create(3, 3)});
        CHECK_EQUAL(9, cs->after.notes()[1].onset().value());
        CHECK(cs->after.notes()[1].condition() == Condition{*Iteration::create(1, 3)});
    }
    // Always sustain extends cleanly without retrigger.
    {
        const auto drone = *Note::create(nid(1), pos(0),  pitch(48), vel(100), SustainedLoop{}, Always{});
        const auto c = *Clip::create(cid(1), dur(8), std::array{drone});
        auto cs = multiplyClip(c, CrossScreenScope::disabled(cid(1)), 3, {});
        CHECK(cs.has_value());
        CHECK_EQUAL(24, cs->after.loopLength().value());
        CHECK_EQUAL(1, cs->after.notes().size());
        CHECK(runTrace(cs->after, 72) == runTrace(c, 72));
    }
    // P009-S: reject conditional sustains (Iteration, FreshPercent, LatchedPercent) for k > 1.
    const std::array<Condition, 3> conds{
        Condition{*Iteration::create(2, 3)},
        Condition{FreshPercent{*Percent::create(50)}},
        Condition{LatchedPercent{*Percent::create(70)}}
    };
    for (const auto& cond : conds) {
        const auto drone = *Note::create(nid(1), pos(0),  pitch(48), vel(100), SustainedLoop{}, cond);
        const auto c = *Clip::create(cid(1), dur(8), std::array{drone});
        for (std::uint32_t k = 2; k <= 4; ++k) {
            auto cs = multiplyClip(c, CrossScreenScope::disabled(cid(1)), k, {});
            CHECK(!cs.has_value());
            CHECK(cs.error() == MultiplyError::UnsupportedConditionalSustain);
        }
    }
    // Overflow & invalid factor & insufficient IDs.
    {
        const auto big = *Clip::create(cid(1), dur(UINT32_MAX), {});
        auto ov = multiplyClip(big, CrossScreenScope::disabled(cid(1)), 2, {});
        CHECK(!ov.has_value());
        CHECK(ov.error() == MultiplyError::LengthOverflow);
        auto zero = multiplyClip(big, CrossScreenScope::disabled(cid(1)), 0, {});
        CHECK(!zero.has_value());
        CHECK(zero.error() == MultiplyError::InvalidFactor);
    }
}

TEST_GROUP(T031RtProjectLifecycle) {};

TEST(T031RtProjectLifecycle, FiniteSectionMaxRepeatsAutoAdvanceAndPartitionInvariance) {
    // Section 0: clip 1 (len 8, note @ 0 dur 2), maxRepeats = 2 -> switches to Section 1 at tick 16.
    // Section 1: clip 2 (len 4, note @ 0 dur 2), maxRepeats = 1 -> switches back to Section 0 at tick 20.
    const auto n1 = *Note::create(nid(1), pos(0),  pitch(60), vel(100), FiniteGate{dur(2)}, Always{});
    const auto n2 = *Note::create(nid(2), pos(0),  pitch(72), vel(90), FiniteGate{dur(2)}, Always{});
    const auto c1 = *Clip::create(cid(1), dur(8), std::array{n1});
    const auto c2 = *Clip::create(cid(2), dur(4), std::array{n2});
    const auto tr = *Track::create(tid(1), TrackKind::Synth, std::array<ClipDefinition, 2>{SynthClip{c1}, SynthClip{c2}});
    const auto s0 = *Section::create(sid(0), 2, std::array{cid(1)});
    const auto s1 = *Section::create(sid(1), 1, std::array{cid(2)});
    const auto proj = *Project::create(std::array{tr}, std::array{s0, s1});

    // Unsplit [0, 24)
    auto wholeSched = *RtProjectScheduler::create(proj, 8, 32);
    CHECK(wholeSched.startFromStopped(tick(0), sid(0)).has_value());
    std::vector<TrackTimedEvent> wholeBuf(64, TrackTimedEvent{tid(1), cid(1), std::nullopt,
        TimedEvent{tick(0), EventKind::Off, {*ActivationId::create(1), nid(1), tick(0)}, pitch(0), vel(1)}});
    auto wholeRes = wholeSched.stepInto(tick(0), tick(24), {}, wholeBuf, {32, 8, 32});
    CHECK(wholeRes.has_value());
    CHECK(wholeRes->sectionSwitched);
    CHECK(wholeSched.activeSection() == sid(0));
    CHECK_EQUAL(20, wholeSched.sectionOrigin().value());

    // Partitioned 1-tick steps [0..24) must match unsplit exactly!
    auto partSched = *RtProjectScheduler::create(proj, 8, 32);
    CHECK(partSched.startFromStopped(tick(0), sid(0)).has_value());
    std::vector<TrackTimedEvent> partOut;
    std::vector<TrackTimedEvent> stepBuf(32, wholeBuf[0]);
    for (std::uint64_t t = 0; t < 24; ++t) {
        auto r = partSched.stepInto(tick(t), tick(t + 1), {}, stepBuf, {32, 8, 32});
        CHECK(r.has_value());
        for (std::size_t i = 0; i < r->eventCount; ++i) partOut.push_back(stepBuf[i]);
    }
    CHECK_EQUAL(wholeRes->eventCount, partOut.size());
    for (std::size_t i = 0; i < partOut.size(); ++i) {
        CHECK(partOut[i] == wholeBuf[i]);
    }
    CHECK(partSched.activeSection() == wholeSched.activeSection());
    CHECK(partSched.sectionOrigin() == wholeSched.sectionOrigin());
}

TEST(T031RtProjectLifecycle, TrackAndDrumRowMuteReleasesImmediatelyAndStopIntoCleansUp) {
    const auto n1 = *Note::create(nid(1), pos(0),  pitch(60), vel(100), FiniteGate{dur(6)}, Always{});
    const auto c1 = *Clip::create(cid(1), dur(8), std::array{n1});
    const auto t1 = *Track::create(tid(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c1}});

    const auto kn = *Note::create(nid(2), pos(0),  pitch(36), vel(110), FiniteGate{dur(6)}, Always{});
    const auto kr = *KitRow::create(rid(1), pitch(36), dur(8), std::array{kn});
    const auto kc = *KitClip::create(cid(2), dur(8), std::array{kr});
    const auto t2 = *Track::create(tid(2), TrackKind::Kit, std::array<ClipDefinition, 1>{kc});

    const auto sec = *Section::create(sid(0), 0, std::array{cid(1), cid(2)});
    const auto proj = *Project::create(std::array{t1, t2}, std::array{sec});

    auto sched = *RtProjectScheduler::create(proj, 8, 16);
    CHECK(sched.startFromStopped(tick(0), sid(0)).has_value());

    std::vector<TrackTimedEvent> buf(16, TrackTimedEvent{tid(1), cid(1), std::nullopt,
        TimedEvent{tick(0), EventKind::Off, {*ActivationId::create(1), nid(1), tick(0)}, pitch(0), vel(1)}});

    // Advance [0, 2): both notes are now sounding.
    auto r1 = sched.stepInto(tick(0), tick(2), {}, buf, {16, 8, 16});
    CHECK(r1.has_value());
    CHECK_EQUAL(2, r1->eventCount);

    // Mute track 1 with 0-sized buffer -> EventLimit, state preserved!
    auto failMute = sched.setTrackMuteInto(tid(1), true, tick(2), std::span<TrackTimedEvent>{});
    CHECK(!failMute.has_value());
    CHECK(failMute.error() == ProjectError::EventLimit);
    CHECK(!sched.isTrackMuted(tid(1)));

    // Mute track 1 with sufficient buffer -> emits immediate Off at tick 2.
    auto okMute = sched.setTrackMuteInto(tid(1), true, tick(2), buf);
    CHECK(okMute.has_value());
    CHECK_EQUAL(1, *okMute);
    CHECK(buf[0].track == tid(1));
    CHECK(buf[0].event.kind == EventKind::Off);
    CHECK_EQUAL(2, buf[0].event.tick.value());
    CHECK(sched.isTrackMuted(tid(1)));

    // Mute Kit row 1 at tick 2 -> emits immediate Off at tick 2.
    auto okRowMute = sched.setDrumRowMuteInto(tid(2), cid(2), rid(1), true, tick(2), buf);
    CHECK(okRowMute.has_value());
    CHECK_EQUAL(1, *okRowMute);
    CHECK(buf[0].drumRow == rid(1));
    CHECK(buf[0].event.kind == EventKind::Off);
    CHECK(sched.isDrumRowMuted(tid(2), cid(2), rid(1)));

    // Step [2, 10): both muted -> 0 events!
    auto silent = sched.stepInto(tick(2), tick(10), {}, buf, {16, 8, 16});
    CHECK(silent.has_value());
    CHECK_EQUAL(0, silent->eventCount);

    // Unmute track 1 at tick 10 -> no retroactive onset at 10, next onset at 10 (origin=10, onset=0).
    auto unmute = sched.setTrackMuteInto(tid(1), false, tick(10), buf);
    CHECK(unmute.has_value());
    CHECK_EQUAL(0, *unmute);
    auto afterUnmute = sched.stepInto(tick(10), tick(12), {}, buf, {16, 8, 16});
    CHECK(afterUnmute.has_value());
    CHECK_EQUAL(1, afterUnmute->eventCount);
    CHECK(buf[0].event.kind == EventKind::On);

    // stopInto at tick 12 releases the sounding note on track 1 and stops playback.
    auto stopped = sched.stopInto(tick(12), buf);
    CHECK(stopped.has_value());
    CHECK_EQUAL(1, *stopped);
    CHECK(buf[0].event.kind == EventKind::Off);
    CHECK(!sched.playing());
}

TEST_GROUP(T032ParameterScopeAndRecording) {};

TEST(T032ParameterScopeAndRecording, InheritancePrecedenceAndReversibleEdits) {
    const auto base = *ParameterTable::create(std::array{
        ParameterEntry{pid(1), 100}, ParameterEntry{pid(2), 200}, ParameterEntry{pid(3), 300}
    });
    const auto clipOv = *ParameterTable::create(std::array{
        ParameterEntry{pid(2), 250}, ParameterEntry{pid(3), 350}
    });
    const auto rowOv = *ParameterTable::create(std::array{
        ParameterEntry{pid(3), 399}, ParameterEntry{pid(4), 444}
    });

    const TrackBaseParameters tb{tid(1), base};
    const ClipParameterOverrides co{tid(1), cid(1), clipOv};
    const DrumRowParameterOverrides ro{tid(1), cid(1), rid(1), rowOv};

    auto r1 = resolveParameter(pid(1), tb, co, ro);
    CHECK(r1.has_value() && r1->has_value());
    CHECK_EQUAL(100, (*r1)->value);
    CHECK((*r1)->source == ParameterSource::TrackBase);

    auto r2 = resolveParameter(pid(2), tb, co, ro);
    CHECK(r2.has_value() && r2->has_value());
    CHECK_EQUAL(250, (*r2)->value);
    CHECK((*r2)->source == ParameterSource::ClipOverride);

    auto r3 = resolveParameter(pid(3), tb, co, ro);
    CHECK(r3.has_value() && r3->has_value());
    CHECK_EQUAL(399, (*r3)->value);
    CHECK((*r3)->source == ParameterSource::DrumRowOverride);

    auto merged = resolveEffectiveParameters(tb, co, ro);
    CHECK(merged.has_value());
    CHECK_EQUAL(4, merged->entries().size());
    CHECK_EQUAL(100, *merged->find(pid(1)));
    CHECK_EQUAL(250, *merged->find(pid(2)));
    CHECK_EQUAL(399, *merged->find(pid(3)));
    CHECK_EQUAL(444, *merged->find(pid(4)));

    // Scope mismatch rejects cleanly.
    const ClipParameterOverrides badCo{tid(2), cid(1), clipOv};
    CHECK(!resolveEffectiveParameters(tb, badCo).has_value());

    // Reversible parameter edit + undo/redo.
    const auto cs = setParameter(base, pid(1), 123);
    CHECK_EQUAL(123, *cs.after.find(pid(1)));
    auto u = cs.undo(cs.after);
    CHECK(u.has_value() && *u == base);
    auto rd = cs.redo(*u);
    CHECK(rd.has_value() && *rd == cs.after);
}

TEST(T032ParameterScopeAndRecording, LiveRecorderQuantizationFlushAndAtomicCommitUndo) {
    const auto clip = *Clip::create(cid(1), dur(16), {});
    auto rec = LiveRecorder::create(cid(1), dur(16), tick(100), dur(4), RecordingLimits{4, 8});

    // Note at tick 103 (rel=3) quantizes to 4; off at 108 -> dur 5.
    CHECK(rec.recordNoteOn(pitch(60), vel(100), tick(103)).has_value());
    // Duplicate held pitch rejected.
    CHECK(!rec.recordNoteOn(pitch(60), vel(90), tick(104)).has_value());
    CHECK(rec.recordNoteOff(pitch(60), tick(108)).has_value());

    // Note at tick 115 (rel=15) quantizes to 16 % 16 == 0 (wrap!); held until flush at 120 -> dur 5.
    CHECK(rec.recordNoteOn(pitch(64), vel(110), tick(115)).has_value());
    auto flushed = rec.flushHeldNotes(tick(120));
    CHECK(flushed.has_value());
    CHECK_EQUAL(1, *flushed);
    CHECK_EQUAL(0, rec.heldCount());
    CHECK_EQUAL(2, rec.completed().size());
    CHECK_EQUAL(4, rec.completed()[0].onset.value());
    CHECK_EQUAL(5, rec.completed()[0].duration.value());
    CHECK_EQUAL(0, rec.completed()[1].onset.value());
    CHECK_EQUAL(5, rec.completed()[1].duration.value());

    const std::array ids{nid(1), nid(2)};
    auto cs = rec.commitToClip(clip, ids);
    CHECK(cs.has_value());
    CHECK_EQUAL(2, cs->after().notes().size());
    auto undone = cs->undo(cs->after());
    CHECK(undone.has_value() && *undone == clip);
}

TEST_GROUP(T033ProjectCodec) {};

TEST(T033ProjectCodec, RoundtripsCompleteMultiTrackProjectAndRejectsTruncations) {
    const auto n1 = *Note::create(nid(1), pos(0),  pitch(60), vel(100), FiniteGate{dur(4)}, FreshPercent{*Percent::create(50)});
    const auto n2 = *Note::create(nid(2), pos(0),  pitch(48), vel(80), SustainedLoop{}, Always{});
    const auto synthClip = *Clip::create(cid(1), dur(16), std::array{n1, n2});
    const auto t1 = *Track::create(tid(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{synthClip}});

    const auto kn1 = *Note::create(nid(3), pos(0),  pitch(36), vel(120), FiniteGate{dur(2)}, *Iteration::create(1, 2));
    const auto kn2 = *Note::create(nid(4), pos(3),  pitch(38), vel(110), FiniteGate{dur(1)}, Always{});
    const auto r1 = *KitRow::create(rid(1), pitch(36), dur(8), std::array{kn1});
    const auto r2 = *KitRow::create(rid(2), pitch(38), dur(6), std::array{kn2});
    const auto kitClip = *KitClip::create(cid(2), dur(8), std::array{r1, r2});
    const auto t2 = *Track::create(tid(2), TrackKind::Kit, std::array<ClipDefinition, 1>{kitClip});

    const auto s0 = *Section::create(sid(0), 2, std::array{cid(1), cid(2)});
    const auto s1 = *Section::create(sid(1), 0, std::array{cid(2)});
    const auto project = *Project::create(std::array{t1, t2}, std::array{s0, s1});

    const ProjectCodecLimits limits{4096, 8, 16, 16, 64, 12};
    auto encoded = encodeProject(project, limits);
    CHECK(encoded.has_value());
    CHECK(encoded->size() > 14);

    auto decoded = decodeProject(*encoded, limits);
    CHECK(decoded.has_value());
    CHECK(*decoded == project);

    // Every strict prefix truncation must fail cleanly.
    for (std::size_t len = 0; len < encoded->size(); ++len) {
        auto bad = decodeProject(std::span<const std::byte>{encoded->data(), len}, limits);
        CHECK(!bad.has_value());
    }

    // Trailing byte rejected.
    auto withTrailing = *encoded;
    withTrailing.push_back(std::byte{0});
    auto trailingRes = decodeProject(withTrailing, limits);
    CHECK(!trailingRes.has_value());
    CHECK(trailingRes.error() == ProjectCodecError::TrailingBytes);

    // Cap enforcement before over-allocation.
    auto byteCap = decodeProject(*encoded, ProjectCodecLimits{encoded->size() - 1, 8, 16, 16, 64, 12});
    CHECK(!byteCap.has_value());
    CHECK(byteCap.error() == ProjectCodecError::ByteLimit);

    auto trackCap = decodeProject(*encoded, ProjectCodecLimits{4096, 1, 16, 16, 64, 12});
    CHECK(!trackCap.has_value());
    CHECK(trackCap.error() == ProjectCodecError::TrackLimit);
}
