// SPDX-License-Identifier: GPL-3.0-or-later
#include "rt_step.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>
#include <vector>

using namespace deluge::core;
using namespace deluge::core::audio;
using namespace deluge::core::rt;

namespace {
Clip makeRichTestClip() {
    std::vector<Note> notes;
    // Finite Always note
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)}, Always{}));
    // Sustained Always drone
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(48),
                                  *Velocity::create(80), SustainedLoop{}, Always{}));
    // Exclusive 50/50 FreshPercent pair at tick 4
    notes.push_back(*Note::create(*NoteId::create(3), *TickPosition::create(4), *Pitch::create(64),
                                  *Velocity::create(90), FiniteGate{*TickDuration::create(4)},
                                  FreshPercent{*Percent::create(50)}));
    notes.push_back(*Note::create(*NoteId::create(4), *TickPosition::create(4), *Pitch::create(67),
                                  *Velocity::create(95), FiniteGate{*TickDuration::create(4)},
                                  FreshPercent{*Percent::create(50)}));
    // LatchedPercent at tick 8
    notes.push_back(*Note::create(*NoteId::create(5), *TickPosition::create(8), *Pitch::create(72),
                                  *Velocity::create(110), FiniteGate{*TickDuration::create(4)},
                                  LatchedPercent{*Percent::create(50)}));
    // Iteration 2-of-2 at tick 12
    notes.push_back(*Note::create(*NoteId::create(6), *TickPosition::create(12), *Pitch::create(76),
                                  *Velocity::create(105), FiniteGate{*TickDuration::create(4)},
                                  *Iteration::create(2, 2)));
    return *Clip::create(*ClipId::create(1), *TickDuration::create(16), notes);
}

SampleClock makeClock() {
    return SampleClock{
        *SampleRate::create(44100),
        *BPM::create(120),
        *TicksPerQuarter::create(24),
        *AbsoluteTick::create(0),
        *SampleFrame::create(0),
    };
}

SinePatch makePatch() {
    return SinePatch(*AttackFrames::create(16), *DecayFrames::create(32),
                     *SustainMilli::create(700), *ReleaseFrames::create(24),
                     *MasterGainMilli::create(500));
}
} // namespace

TEST_GROUP(CoreRtStep) {};

TEST(CoreRtStep, PartitionedRtStepMatchesHostFunctionalPipelineExactly) {
    const auto clip = makeRichTestClip();
    const auto clock = makeClock();
    const auto patch = makePatch();
    const std::array<int, 16> tickets = {3, 12, 7, 18, 0, 19, 5, 11, 2, 14, 9, 1, 16, 4, 8, 15};
    const std::uint64_t totalTicks = 48; // 3 full loops

    // 1. Reference unsplit host functional pipeline
    auto hostPlayer = *ClipPlayer::activate(clip, *ActivationId::create(1), *AbsoluteTick::create(0));
    auto hostSched = *hostPlayer.scheduleBounded(
        *AbsoluteTick::create(0), *AbsoluteTick::create(totalTicks), tickets, {128, 32, 128});
    auto hostSampleEvents = *mapSampleEvents(clock, hostSched.events, 128);
    const auto endFrame = *clock.map(*AbsoluteTick::create(totalTicks));
    auto hostRenderer = Renderer::empty(clock.rate, patch, *SampleFrame::create(0));
    auto hostRendered = *renderBlock(
        hostRenderer, *SampleFrame::create(0), endFrame, hostSampleEvents,
        {static_cast<std::size_t>(endFrame.value()), 32, 128});

    // 2. Partitioned RT pipeline (4-tick blocks) into caller-owned fixed buffers
    auto rtPlayer = *RtClipPlayer::create(clip, *ActivationId::create(1), *AbsoluteTick::create(0), 32);
    auto rtRenderer = *RtRenderer::create(clock.rate, patch, *SampleFrame::create(0), 32, 64);

    std::vector<TimedEvent> rtAllTimed;
    std::vector<SampleEvent> rtAllSample;
    std::vector<float> rtAllMono;
    std::size_t ticketOffset = 0;

    const TimedEvent dummyTimed{*AbsoluteTick::create(0), EventKind::Off,
                                {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                *Pitch::create(0), *Velocity::create(1)};
    const SampleEvent dummySample{*SampleFrame::create(0), EventKind::Off,
                                  {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                  *Pitch::create(0), *Velocity::create(1)};
    std::vector<TimedEvent> timedBuf(64, dummyTimed);
    std::vector<SampleEvent> sampleBuf(64, dummySample);

    std::vector<float> audioBuf(8192, 0.0F);

    for (std::uint64_t t = 0; t < totalTicks; t += 4) {
        const auto tBegin = *AbsoluteTick::create(t);
        const auto tEnd = *AbsoluteTick::create(t + 4);
        const auto fBegin = *clock.map(tBegin);
        const auto fEnd = *clock.map(tEnd);
        const auto frames = static_cast<std::size_t>(fEnd.value() - fBegin.value());

        auto step = stepAudioBlock(
            rtPlayer, clock, rtRenderer,
            RtStepParams{tBegin, tEnd, fBegin, fEnd,
                         std::span<const int>(tickets).subspan(ticketOffset),
                         {64, 32, 64}, {frames, 32, 64}},
            {timedBuf, sampleBuf, std::span<float>(audioBuf).subspan(0, frames)});
        CHECK_TRUE(step.has_value());
        CHECK_EQUAL(frames, step->framesRendered);
        ticketOffset += step->ticketsConsumed;
        for (std::size_t i = 0; i < step->timedEventCount; ++i) rtAllTimed.push_back(timedBuf[i]);
        for (std::size_t i = 0; i < step->sampleEventCount; ++i) rtAllSample.push_back(sampleBuf[i]);
        for (std::size_t i = 0; i < step->framesRendered; ++i) rtAllMono.push_back(audioBuf[i]);
    }

    CHECK_EQUAL(hostSched.ticketsConsumed, ticketOffset);
    CHECK_EQUAL(hostSched.events.size(), rtAllTimed.size());
    for (std::size_t i = 0; i < hostSched.events.size(); ++i) {
        CHECK_TRUE(hostSched.events[i] == rtAllTimed[i]);
    }
    CHECK_EQUAL(hostSampleEvents.size(), rtAllSample.size());
    for (std::size_t i = 0; i < hostSampleEvents.size(); ++i) {
        CHECK_TRUE(hostSampleEvents[i] == rtAllSample[i]);
    }
    CHECK_EQUAL(hostRendered.mono.size(), rtAllMono.size());
    for (std::size_t i = 0; i < hostRendered.mono.size(); ++i) {
        DOUBLES_EQUAL(static_cast<double>(hostRendered.mono[i]), static_cast<double>(rtAllMono[i]), 1e-6);
    }
    CHECK_TRUE(rtPlayer.cursor() == hostPlayer.state().cursor);
    CHECK_TRUE(rtPlayer.history() == hostPlayer.state().history);
    CHECK_EQUAL(hostPlayer.state().sounding.size(), rtPlayer.sounding().size());
    for (std::size_t i = 0; i < rtPlayer.sounding().size(); ++i) {
        CHECK_TRUE(hostPlayer.state().sounding[i] == rtPlayer.sounding()[i]);
    }
    CHECK_EQUAL(hostRendered.proposed.voices().size(), rtRenderer.voices().size());
    for (std::size_t i = 0; i < rtRenderer.voices().size(); ++i) {
        CHECK_TRUE(hostRendered.proposed.voices()[i] == rtRenderer.voices()[i]);
    }
}

TEST(CoreRtStep, AtomicRollbackOnErrorInScheduleMapAndRender) {
    const auto clip = makeRichTestClip();
    const auto clock = makeClock();
    const auto patch = makePatch();
    const std::array<int, 4> tickets = {5, 10, 15, 2};

    auto rtPlayer = *RtClipPlayer::create(clip, *ActivationId::create(1), *AbsoluteTick::create(0), 16);
    auto rtRenderer = *RtRenderer::create(clock.rate, patch, *SampleFrame::create(0), 16, 32);

    const TimedEvent dummyTimed{*AbsoluteTick::create(0), EventKind::Off,
                                {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                *Pitch::create(0), *Velocity::create(1)};
    const SampleEvent dummySample{*SampleFrame::create(0), EventKind::Off,
                                  {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                  *Pitch::create(0), *Velocity::create(1)};
    std::vector<TimedEvent> timedBuf(16, dummyTimed);
    std::vector<SampleEvent> sampleBuf(16, dummySample);

    const auto f0 = *SampleFrame::create(0);
    const auto fEnd = *clock.map(*AbsoluteTick::create(8));
    const auto frames = static_cast<std::size_t>(fEnd.value());
    std::vector<float> audioBuf(frames, 0.0F);

    // Case 1: Schedule fails (event buffer too small: 1 < 2 events at tick 0)
    auto err1 = stepAudioBlock(
        rtPlayer, clock, rtRenderer,
        RtStepParams{*AbsoluteTick::create(0), *AbsoluteTick::create(8), f0, fEnd,
                     tickets, {16, 16, 16}, {frames, 16, 16}},
        {std::span<TimedEvent>(timedBuf).subspan(0, 1), sampleBuf, std::span<float>(audioBuf).subspan(0, frames)});
    CHECK_FALSE(err1.has_value());
    CHECK_TRUE(err1.error().kind == RtStepErrorKind::Playback);
    CHECK_TRUE(std::get<PlaybackError>(err1.error().detail) == PlaybackError::EventLimit);
    CHECK_EQUAL(0u, rtPlayer.cursor().value());
    CHECK_EQUAL(0u, rtPlayer.sounding().size());
    CHECK_EQUAL(0u, rtRenderer.cursor().value());

    // Case 2: Schedule succeeds, mapSampleEventsInto fails (sampleEvents buffer too small)
    auto err2 = stepAudioBlock(
        rtPlayer, clock, rtRenderer,
        RtStepParams{*AbsoluteTick::create(0), *AbsoluteTick::create(8), f0, fEnd,
                     tickets, {16, 16, 16}, {frames, 16, 16}},
        {timedBuf, std::span<SampleEvent>(sampleBuf).subspan(0, 1), std::span<float>(audioBuf).subspan(0, frames)});
    CHECK_FALSE(err2.has_value());
    CHECK_TRUE(err2.error().kind == RtStepErrorKind::SampleClock);
    CHECK_TRUE(std::get<SampleClockError>(err2.error().detail) == SampleClockError::EventLimit);
    // Player MUST be rolled back atomically!
    CHECK_EQUAL(0u, rtPlayer.cursor().value());
    CHECK_EQUAL(0u, rtPlayer.sounding().size());
    CHECK_EQUAL(0u, rtRenderer.cursor().value());

    // Case 3: Schedule + map succeed, renderInto fails (voice limit 1 < 2 notes at tick 0)
    auto err3 = stepAudioBlock(
        rtPlayer, clock, rtRenderer,
        RtStepParams{*AbsoluteTick::create(0), *AbsoluteTick::create(8), f0, fEnd,
                     tickets, {16, 16, 16}, {frames, 1, 16}},
        {timedBuf, sampleBuf, std::span<float>(audioBuf).subspan(0, frames)});
    CHECK_FALSE(err3.has_value());
    CHECK_TRUE(err3.error().kind == RtStepErrorKind::Render);
    CHECK_TRUE(std::get<RenderError>(err3.error().detail) == RenderError::VoiceLimit);
    // Both player AND renderer MUST remain in pre-step state!
    CHECK_EQUAL(0u, rtPlayer.cursor().value());
    CHECK_EQUAL(0u, rtPlayer.sounding().size());
    CHECK_EQUAL(0u, rtRenderer.cursor().value());
    CHECK_EQUAL(0u, rtRenderer.voices().size());

    // Case 4: Immediate retry with sufficient caps succeeds cleanly
    auto ok = stepAudioBlock(
        rtPlayer, clock, rtRenderer,
        RtStepParams{*AbsoluteTick::create(0), *AbsoluteTick::create(8), f0, fEnd,
                     tickets, {16, 16, 16}, {frames, 16, 16}},
        {timedBuf, sampleBuf, std::span<float>(audioBuf).subspan(0, frames)});
    CHECK_TRUE(ok.has_value());
    CHECK_EQUAL(8u, rtPlayer.cursor().value());
    CHECK_EQUAL(fEnd.value(), rtRenderer.cursor().value());
}

TEST(CoreRtStep, EmptyWindowAndFromPlayerAdoption) {
    const auto clip = makeRichTestClip();
    const auto clock = makeClock();
    const auto patch = makePatch();

    // Adopt a repositioned ClipPlayer into RtClipPlayer
    auto host = *ClipPlayer::activate(clip, *ActivationId::create(1), *AbsoluteTick::create(0));
    auto repo = *repositionClip(host, *AbsoluteTick::create(0), *MusicalPosition::create(16), *ActivationId::create(2));
    auto rt = *RtClipPlayer::fromPlayer(repo.player, 16);
    CHECK_EQUAL(16u, rt.musicalOrigin().value());
    CHECK_EQUAL(2u, rt.activation().value());

    // Empty window succeeds with 0 events and 0 frames
    auto rtRenderer = *RtRenderer::create(clock.rate, patch, *SampleFrame::create(0), 16, 16);
    auto step = stepAudioBlock(
        rt, clock, rtRenderer,
        RtStepParams{*AbsoluteTick::create(0), *AbsoluteTick::create(0),
                     *SampleFrame::create(0), *SampleFrame::create(0),
                     {}, {16, 16, 16}, {0, 16, 16}},
        {{}, {}, {}});
    CHECK_TRUE(step.has_value());
    CHECK_EQUAL(0u, step->timedEventCount);
    CHECK_EQUAL(0u, step->framesRendered);
}

TEST(CoreRtStep, ActivateInPlaceRejectsActivePlayerUntilStopped) {
    const auto clip = makeRichTestClip();
    auto rt = *RtClipPlayer::create(clip, *ActivationId::create(1), *AbsoluteTick::create(0), 16);
    const TimedEvent dummy{*AbsoluteTick::create(0), EventKind::Off,
                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                           *Pitch::create(0), *Velocity::create(1)};
    std::vector<TimedEvent> buf(16, dummy);

    // Schedule so notes are actively sounding
    auto res = rt.scheduleInto(*AbsoluteTick::create(0), *AbsoluteTick::create(4), {}, buf, {16, 16, 16});
    CHECK_TRUE(res.has_value());
    CHECK_TRUE(rt.active());
    CHECK_EQUAL(2u, rt.sounding().size());

    // Calling activateInPlace while active must fail and preserve sounding voices
    auto badReactivate = rt.activateInPlace(*ActivationId::create(2), *AbsoluteTick::create(4));
    CHECK_FALSE(badReactivate.has_value());
    CHECK_TRUE(badReactivate.error() == PlaybackError::InvalidWindow);
    CHECK_TRUE(rt.active());
    CHECK_EQUAL(2u, rt.sounding().size());
    CHECK_EQUAL(1u, rt.activation().value());

    // After explicit stopInto, activateInPlace succeeds cleanly
    auto released = rt.stopInto(*AbsoluteTick::create(4), buf);
    CHECK_TRUE(released.has_value());
    CHECK_EQUAL(2u, *released);
    CHECK_FALSE(rt.active());

    auto goodReactivate = rt.activateInPlace(*ActivationId::create(2), *AbsoluteTick::create(4));
    CHECK_TRUE(goodReactivate.has_value());
    CHECK_TRUE(rt.active());
    CHECK_EQUAL(2u, rt.activation().value());
    CHECK_EQUAL(4u, rt.cursor().value());
}
