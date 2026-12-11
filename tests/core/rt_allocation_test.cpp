// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "rt_step.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <vector>

using namespace deluge::core;
using namespace deluge::core::audio;
using namespace deluge::core::rt;

TEST_GROUP(CoreRtZeroAllocation) {};

TEST(CoreRtZeroAllocation, SteadyStateAudioBlockStepPerformsZeroDynamicAllocations) {
    // Non-RT setup phase (allocations permitted here).
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(6)}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(48),
                                  *Velocity::create(80), SustainedLoop{}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(3), *TickPosition::create(4), *Pitch::create(64),
                                  *Velocity::create(90), FiniteGate{*TickDuration::create(4)},
                                  FreshPercent{*Percent::create(50)}));
    notes.push_back(*Note::create(*NoteId::create(4), *TickPosition::create(4), *Pitch::create(67),
                                  *Velocity::create(95), FiniteGate{*TickDuration::create(4)},
                                  FreshPercent{*Percent::create(50)}));
    notes.push_back(*Note::create(*NoteId::create(5), *TickPosition::create(8), *Pitch::create(72),
                                  *Velocity::create(110), FiniteGate{*TickDuration::create(4)},
                                  LatchedPercent{*Percent::create(50)}));
    notes.push_back(*Note::create(*NoteId::create(6), *TickPosition::create(12), *Pitch::create(76),
                                  *Velocity::create(105), FiniteGate{*TickDuration::create(4)},
                                  *Iteration::create(2, 2)));
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(16), notes);
    const SampleClock clock{
        *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24),
        *AbsoluteTick::create(0), *SampleFrame::create(0)};
    const SinePatch patch(*AttackFrames::create(16), *DecayFrames::create(32),
                          *SustainMilli::create(700), *ReleaseFrames::create(24),
                          *MasterGainMilli::create(500));

    auto rtPlayer = *RtClipPlayer::create(clip, *ActivationId::create(1), *AbsoluteTick::create(0), 32);
    auto rtRenderer = *RtRenderer::create(clock.rate, patch, *SampleFrame::create(0), 32, 64);

    const std::array<int, 16> tickets = {3, 12, 7, 18, 0, 19, 5, 11, 2, 14, 9, 1, 16, 4, 8, 15};
    const TimedEvent dummyTimed{*AbsoluteTick::create(0), EventKind::Off,
                                {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                *Pitch::create(0), *Velocity::create(1)};
    const SampleEvent dummySample{*SampleFrame::create(0), EventKind::Off,
                                  {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                  *Pitch::create(0), *Velocity::create(1)};
    std::vector<TimedEvent> timedBuf(64, dummyTimed);
    std::vector<SampleEvent> sampleBuf(64, dummySample);

    std::vector<float> audioBuf(8192, 0.0F);

    // Steady-state RT loop: failAt = 1 ensures ANY single heap allocation throws std::bad_alloc.
    std::size_t totalEvents = 0;
    std::size_t totalFrames = 0;
    std::size_t ticketOffset = 0;
    bool allSucceeded = true;
    const std::size_t liveBefore = allocation_observer::live;
    std::size_t observedAllocs = 0;
    bool hitFault = false;

    {
        allocation_observer::Scope guard(1);
        for (std::uint64_t t = 0; t < 48; t += 4) {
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
            if (!step) {
                allSucceeded = false;
                break;
            }
            totalEvents += step->timedEventCount;
            totalFrames += step->framesRendered;
            ticketOffset += step->ticketsConsumed;
        }
        // Also verify zero-allocation rollback path inside the same RT guard!
        const auto fCur = rtRenderer.cursor();
        const auto fNext = *clock.map(*AbsoluteTick::create(52));
        const auto frames = static_cast<std::size_t>(fNext.value() - fCur.value());
        auto forcedRollback = stepAudioBlock(
            rtPlayer, clock, rtRenderer,
            RtStepParams{*AbsoluteTick::create(48), *AbsoluteTick::create(52), fCur, fNext,
                         std::span<const int>(tickets).subspan(ticketOffset),
                         {64, 32, 64}, {frames, 0, 64}}, // voice limit 0 forces render rollback
            {timedBuf, sampleBuf, std::span<float>(audioBuf).subspan(0, frames)});
        if (forcedRollback.has_value()) allSucceeded = false;

        observedAllocs = allocation_observer::observed;
        hitFault = allocation_observer::hit;
    }

    const std::size_t liveAfter = allocation_observer::live;
    CHECK_TRUE(allSucceeded);
    CHECK_EQUAL(0u, observedAllocs);
    CHECK_FALSE(hitFault);
    CHECK_EQUAL(liveBefore, liveAfter);
    CHECK_TRUE(totalEvents > 0);
    CHECK_TRUE(totalFrames > 0);
    CHECK_EQUAL(48u, rtPlayer.cursor().value());
}
