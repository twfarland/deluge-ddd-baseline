// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "platform_shell.hpp"
#include "CppUTest/TestHarness.h"
#include <array>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::adapters::platform;

TEST_GROUP(Layer4ZeroAllocIsr) {};

TEST(Layer4ZeroAllocIsr, ApplicationShellIsrAndSpscCommandsPerformZeroHeapAllocations) {
    // Non-RT composition root setup.
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(4), *Pitch::create(67),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1, n2});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(8), std::array{n2});
    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(0), *Pitch::create(48),
        *Velocity::create(105), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto c3 = *Clip::create(*ClipId::create(3), *TickDuration::create(8), std::array{n3});
    const auto tr1 = *Track::create(
        *TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 2>{SynthClip{c1}, SynthClip{c2}});
    const auto tr2 = *Track::create(
        *TrackId::create(2), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c3}});
    const auto sec0 = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1), *ClipId::create(3)});
    const auto sec1 = *Section::create(*SectionId::create(1), 1, std::array{*ClipId::create(2), *ClipId::create(3)});
    auto projRes = Project::create(std::array{tr1, tr2}, std::array{sec0, sec1});
    CHECK(projRes.has_value());

    auto shellRes = DelugeApplicationShell::create(
        *projRes, {}, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    CHECK(shellRes.has_value());
    auto shell = std::move(*shellRes);

    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outL{};
    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outR{};

    bool allOk = true;
    std::size_t observed = 999;
    bool hit = true;

    // Steady-state ISR + SPSC handoff proof: fail on very first heap allocation (ordinal 1)!
    {
        allocation_observer::Scope guard(1);
        for (std::size_t blk = 0; blk < 48; ++blk) {
            if (blk == 8) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::LaunchSection, 1u, 16u, false}).has_value();
            } else if (blk == 16) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 1u, 0u, true}).has_value();
            } else if (blk == 22) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 32u, true}).has_value();
            } else if (blk == 28) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 0u, false}).has_value();
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 1u, 0u, false}).has_value();
            } else if (blk == 34) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::StopTransport, 0u, 0u, false}).has_value();
            } else if (blk == 40) {
                allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::StartTransport, 0u, 0u, false}).has_value();
            }
            allOk = allOk && shell.processAudioIsrBlock({outL, outR}).has_value();
        }
        observed = allocation_observer::observed;
        hit = allocation_observer::hit;
    }

    CHECK(allOk);
    CHECK_EQUAL(0u, observed);
    CHECK(!hit);
    CHECK_EQUAL(48u, shell.isrStats().blocksProcessed);
}
