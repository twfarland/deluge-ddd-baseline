// SPDX-License-Identifier: GPL-3.0-or-later
#include "rt_step.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <vector>

using namespace deluge::core;
using namespace deluge::core::audio;
using namespace deluge::core::rt;

int main() {
    std::vector<Note> notes;
    notes.push_back(*Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                                  *Velocity::create(100), FiniteGate{*TickDuration::create(12)}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(48),
                                  *Velocity::create(70), SustainedLoop{}, Always{}));
    notes.push_back(*Note::create(*NoteId::create(3), *TickPosition::create(12), *Pitch::create(67),
                                  *Velocity::create(90), FiniteGate{*TickDuration::create(12)},
                                  *Iteration::create(1, 2)));
    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(24), notes);
    const SampleClock clock{
        *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24),
        *AbsoluteTick::create(0), *SampleFrame::create(0)};
    const SinePatch patch(*AttackFrames::create(32), *DecayFrames::create(64),
                          *SustainMilli::create(750), *ReleaseFrames::create(48),
                          *MasterGainMilli::create(500));

    // Host functional reference across 48 ticks (2 full loops)
    auto hostPlayer = *ClipPlayer::activate(clip, *ActivationId::create(1), *AbsoluteTick::create(0));
    auto hostSched = *hostPlayer.scheduleBounded(
        *AbsoluteTick::create(0), *AbsoluteTick::create(48), {}, {64, 16, 64});
    auto hostMapped = *mapSampleEvents(clock, hostSched.events, 64);
    const auto totalFrames = *clock.map(*AbsoluteTick::create(48));
    auto hostRendered = *renderBlock(
        Renderer::empty(clock.rate, patch, *SampleFrame::create(0)),
        *SampleFrame::create(0), totalFrames, hostMapped,
        {static_cast<std::size_t>(totalFrames.value()), 16, 64});

    // Steady-state RT execution in 6-tick blocks into caller-owned buffers
    auto rtPlayer = *RtClipPlayer::create(clip, *ActivationId::create(1), *AbsoluteTick::create(0), 16);
    auto rtRenderer = *RtRenderer::create(clock.rate, patch, *SampleFrame::create(0), 16, 64);
    const TimedEvent dummyTimed{*AbsoluteTick::create(0), EventKind::Off,
                                {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                *Pitch::create(0), *Velocity::create(1)};
    const SampleEvent dummySample{*SampleFrame::create(0), EventKind::Off,
                                  {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                  *Pitch::create(0), *Velocity::create(1)};
    std::vector<TimedEvent> timedBuf(64, dummyTimed);
    std::vector<SampleEvent> sampleBuf(64, dummySample);
    std::vector<float> blockAudio(8192, 0.0F);
    std::vector<float> fullRtAudio;
    fullRtAudio.reserve(static_cast<std::size_t>(totalFrames.value()));

    for (std::uint64_t t = 0; t < 48; t += 6) {
        const auto tBegin = *AbsoluteTick::create(t);
        const auto tEnd = *AbsoluteTick::create(t + 6);
        const auto fBegin = *clock.map(tBegin);
        const auto fEnd = *clock.map(tEnd);
        const auto frames = static_cast<std::size_t>(fEnd.value() - fBegin.value());
        auto step = stepAudioBlock(
            rtPlayer, clock, rtRenderer,
            RtStepParams{tBegin, tEnd, fBegin, fEnd, {}, {64, 16, 64}, {frames, 16, 64}},
            {timedBuf, sampleBuf, std::span<float>(blockAudio).subspan(0, frames)});
        if (!step) {
            std::cerr << "RT step failed\n";
            return 1;
        }
        for (std::size_t i = 0; i < step->framesRendered; ++i) fullRtAudio.push_back(blockAudio[i]);
    }

    if (fullRtAudio.size() != hostRendered.mono.size()) {
        std::cerr << "Frame count mismatch\n";
        return 2;
    }
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < fullRtAudio.size(); ++i) {
        const double d = std::fabs(static_cast<double>(fullRtAudio[i]) - static_cast<double>(hostRendered.mono[i]));
        if (d > maxDiff) maxDiff = d;
    }
    if (maxDiff > 1e-6) {
        std::cerr << "PCM mismatch: maxDiff=" << maxDiff << "\n";
        return 3;
    }
    std::cout << "CoreRtPlay OK: " << fullRtAudio.size() << " frames, maxDiff=" << maxDiff << "\n";
    return 0;
}
