// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "oled_framebuffer.hpp"
#include "pad_grid_renderer.hpp"
#include "din_midi_stream.hpp"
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

TEST(Layer4ZeroAllocIsr, MultiTrackFourEngineHydratedShellPerformsZeroHeapAllocations) {
    // 4 tracks covering EVERY Layer 3 engine: Subtractive + FM + Wavetable + Sample/Kit!
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(0), *Pitch::create(67),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(0), *Pitch::create(55),
        *Velocity::create(95), FiniteGate{*TickDuration::create(8)}, Always{});
    const auto n4 = *Note::create(
        *NoteId::create(4), *TickPosition::create(0), *Pitch::create(36),
        *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{});

    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(8), std::array{n2});
    const auto c3 = *Clip::create(*ClipId::create(3), *TickDuration::create(8), std::array{n3});
    const auto kr = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(4), std::array{n4});
    const auto c4 = *KitClip::create(*ClipId::create(4), *TickDuration::create(8), std::array{kr});

    const auto tr1 = *Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c1}});
    const auto tr2 = *Track::create(*TrackId::create(2), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c2}});
    const auto tr3 = *Track::create(*TrackId::create(3), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c3}});
    const auto tr4 = *Track::create(*TrackId::create(4), TrackKind::Kit, std::array<ClipDefinition, 1>{c4});
    const auto sec = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1), *ClipId::create(2), *ClipId::create(3), *ClipId::create(4)});
    auto projRes = Project::create(std::array{tr1, tr2, tr3, tr4}, std::array{sec});
    CHECK(projRes.has_value());

    deluge::adapters::persistence::ImportedPatchSummary p1{}; p1.name = "Sub"; p1.osc1Type = "saw";
    deluge::adapters::persistence::ImportedPatchSummary p2{}; p2.name = "Fm"; p2.mode = "fm"; p2.osc1Type = "fm";
    deluge::adapters::persistence::ImportedPatchSummary p3{}; p3.name = "Wt"; p3.osc1Type = "wavetable";
    deluge::adapters::persistence::ImportedPatchSummary p4{}; p4.name = "Kit";
    auto shellRes = DelugeApplicationShell::create(
        *projRes, {p1, p2, p3, p4}, *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    CHECK(shellRes.has_value());
    auto shell = std::move(*shellRes);

    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outL{};
    std::array<float, DelugeApplicationShell::kHardwareBlockFrames> outR{};

    bool allOk = true;
    std::size_t observed = 999;
    bool hit = true;
    {
        allocation_observer::Scope guard(1);
        for (std::size_t blk = 0; blk < 32; ++blk) {
            if (blk == 4) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTempoBpm, 136u, 0u, false}).has_value();
            if (blk == 6) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTrackFilter, 1u, (350ULL << 16u) | 400ULL, false}).has_value();
            if (blk == 8) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::AuditionNoteOn, 1u, (100ULL << 8u) | 64ULL, false}).has_value();
            if (blk == 10) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 4u, 0u, true}).has_value();
            if (blk == 14) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::AuditionNoteOff, 1u, 64u, false}).has_value();
            if (blk == 18) allOk = allOk && shell.enqueueIsrCommand({IsrCommandKind::SetTrackMute, 4u, 0u, false}).has_value();
            allOk = allOk && shell.processAudioIsrBlock({outL, outR}).has_value();
        }
        observed = allocation_observer::observed;
        hit = allocation_observer::hit;
    }

    CHECK(allOk);
    CHECK_EQUAL(0u, observed);
    CHECK(!hit);
    CHECK_EQUAL(4u, shell.hydratedTrackCount());

    // Also prove 128x48 OLED status & browser rendering performs 0 dynamic heap allocations!
    deluge::adapters::ui::OledFramebuffer fb;
    deluge::adapters::ui::OledStatusSnapshot snap{};
    snap.songName = "LIVE.XML";
    snap.bpm = 128;
    snap.playing = true;
    snap.sdMounted = true;
    const std::array<std::string_view, 2> songs{"A.XML", "B.XML"};
    deluge::adapters::ui::PadGridRgbFrame grid;
    deluge::adapters::ui::PadGridSessionSnapshot gsnap{};
    gsnap.trackCount = 4;
    gsnap.playing = true;
    std::array<std::uint8_t, deluge::adapters::ui::PadGridRgbFrame::kPicPairPacketBytes> pkt{};
    deluge::adapters::ui::QuadratureEncoderState enc;
    deluge::adapters::io::DinMidiByteParser midi;
    std::size_t oledObs = 999;
    bool oledHit = true;
    {
        allocation_observer::Scope guard(1);
        deluge::adapters::ui::renderOledStatusScreen(fb, snap);
        deluge::adapters::ui::renderOledSongBrowser(fb, songs, 1u);
        deluge::adapters::ui::renderPadGridSession(grid, gsnap);
        grid.encodePicColumnPairPacket(0u, pkt);
        (void)enc.observe(true, false, false);
        (void)midi.feed(0x90u);
        (void)midi.feed(60u);
        (void)midi.feed(100u);
        oledObs = allocation_observer::observed;
        oledHit = allocation_observer::hit;
    }
    CHECK_EQUAL(0u, oledObs);
    CHECK(!oledHit);
}
