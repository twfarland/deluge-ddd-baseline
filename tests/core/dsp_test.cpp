// SPDX-License-Identifier: GPL-3.0-or-later
#include "CppUTest/TestHarness.h"

#include "legacy_voice_engine.hpp"
#include "official_xml_importer.hpp"
#include "project.hpp"
#include "rt_step.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::dsp;
using namespace deluge::adapters::persistence;

std::string readFixtureFile(const char* name) {
    const std::string path = std::string(DELUGE_FIXTURES_DIR) + "/" + name;
    std::ifstream in(path, std::ios::binary);
    CHECK_TRUE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

SampleEvent makeEvent(std::uint64_t frame, EventKind kind, std::uint32_t noteId, int pitch, int vel = 100) {
    return SampleEvent{
        SampleFrame::create(frame).value(),
        kind,
        EventIdentity{
            ActivationId::create(1).value(),
            NoteId::create(noteId).value(),
            AbsoluteTick::create(0).value(),
            std::nullopt},
        Pitch::create(pitch).value(),
        Velocity::create(static_cast<std::uint8_t>(vel)).value(),
    };
}

} // namespace

TEST_GROUP(T026_LegacyDspAdapter) {};

TEST(T026_LegacyDspAdapter, PatchValidationAndClipOverrideRespectsAdrA023) {
    auto badSustain = PatchDefinition::create(Waveform::Saw, EnvelopeSpec{16, 32, 1.5f, 24}, FilterSpec{}, 0.5f);
    CHECK_FALSE(badSustain.has_value());
    CHECK_EQUAL(static_cast<int>(PatchError::InvalidSustainLevel), static_cast<int>(badSustain.error()));

    auto badRes = PatchDefinition::create(Waveform::Saw, EnvelopeSpec{}, FilterSpec{FilterKind::LowPassSvf, 0.5f, 0.99f}, 0.5f);
    CHECK_FALSE(badRes.has_value());
    CHECK_EQUAL(static_cast<int>(PatchError::InvalidResonance), static_cast<int>(badRes.error()));

    auto base = PatchDefinition::create(Waveform::Saw, EnvelopeSpec{16, 32, 0.7f, 24},
                                        FilterSpec{FilterKind::LowPassSvf, 0.65f, 0.15f}, 0.5f);
    CHECK_TRUE(base.has_value());

    PatchOverride ov{};
    ov.releaseFrames = 48U;
    ov.cutoffNormalized = 0.4f;
    auto overridden = applyPatchOverride(*base, ov);
    CHECK_TRUE(overridden.has_value());
    // Base Track patch remains unmodified; overridden copy reflects clip override.
    CHECK_EQUAL(24U, base->envelope().releaseFrames);
    CHECK_EQUAL(48U, overridden->envelope().releaseFrames);
    DOUBLES_EQUAL(0.65, base->filter().cutoffNormalized, 1e-6);
    DOUBLES_EQUAL(0.4, overridden->filter().cutoffNormalized, 1e-6);
}

TEST(T026_LegacyDspAdapter, PartitionedRenderingMatchesUnsplitBitForBit) {
    const auto rate = SampleRate::create(44100).value();
    const auto patch = PatchDefinition::create(
        Waveform::Saw, EnvelopeSpec{16, 32, 0.7f, 48},
        FilterSpec{FilterKind::LowPassSvf, 0.6f, 0.2f}, 0.5f).value();

    auto engFull = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 8).value();
    auto engPart = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 8).value();

    const std::array<SampleEvent, 3> events = {
        makeEvent(0, EventKind::On, 1, 60, 100),
        makeEvent(100, EventKind::On, 2, 67, 80),
        makeEvent(300, EventKind::Off, 1, 60, 100),
    };

    std::array<std::int32_t, 512> fullQ31{};
    auto resFull = engFull.renderBlockQ31(SampleFrame::create(0).value(), SampleFrame::create(512).value(),
                                          events, fullQ31);
    CHECK_TRUE(resFull.has_value());
    CHECK_EQUAL(512U, resFull->framesRendered);
    CHECK_EQUAL(1U, resFull->activeVoicesAfter); // Note 1 released after 48 frames (by 348); Note 2 still active.

    std::array<std::int32_t, 512> partQ31{};
    const std::array<std::size_t, 5> cuts = {0, 64, 100, 300, 512};
    for (std::size_t c = 0; c + 1 < cuts.size(); ++c) {
        std::vector<SampleEvent> sliceEvents;
        for (const auto& ev : events) {
            if (ev.frame.value() >= cuts[c] && ev.frame.value() < cuts[c + 1]) {
                sliceEvents.push_back(ev);
            }
        }
        auto resPart = engPart.renderBlockQ31(
            SampleFrame::create(cuts[c]).value(),
            SampleFrame::create(cuts[c + 1]).value(),
            sliceEvents,
            std::span<std::int32_t>(partQ31.data() + cuts[c], cuts[c + 1] - cuts[c]));
        CHECK_TRUE(resPart.has_value());
    }

    CHECK_EQUAL(engFull.activeVoiceCount(), engPart.activeVoiceCount());
    CHECK_EQUAL(engFull.cursor().value(), engPart.cursor().value());
    for (std::size_t i = 0; i < 512; ++i) {
        CHECK_EQUAL(fullQ31[i], partQ31[i]);
    }
}

TEST(T026_LegacyDspAdapter, ErrorsPreserveEngineStateAtomically) {
    const auto rate = SampleRate::create(44100).value();
    const auto patch = PatchDefinition::create(
        Waveform::Sine, EnvelopeSpec{4, 4, 0.8f, 8}, FilterSpec{}, 0.5f).value();

    auto eng = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 1).value();
    std::array<float, 64> out{};

    // Missing NoteOff identity fails atomically.
    const std::array<SampleEvent, 1> badOff = {makeEvent(0, EventKind::Off, 99, 60)};
    auto errMissing = eng.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(64).value(), badOff, out);
    CHECK_FALSE(errMissing.has_value());
    CHECK_EQUAL(static_cast<int>(EngineError::MissingVoiceIdentity), static_cast<int>(errMissing.error()));
    CHECK_EQUAL(0U, eng.cursor().value());
    CHECK_EQUAL(0U, eng.activeVoiceCount());

    // Capacity exceeded after first NoteOn fails atomically without mutating engine state.
    const std::array<SampleEvent, 2> tooMany = {
        makeEvent(0, EventKind::On, 1, 60),
        makeEvent(10, EventKind::On, 2, 64),
    };
    auto errCap = eng.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(64).value(), tooMany, out);
    CHECK_FALSE(errCap.has_value());
    CHECK_EQUAL(static_cast<int>(EngineError::VoiceCapacityExceeded), static_cast<int>(errCap.error()));
    CHECK_EQUAL(0U, eng.cursor().value());
    CHECK_EQUAL(0U, eng.activeVoiceCount());

    // Buffer too small fails atomically.
    auto errBuf = eng.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(128).value(), {}, out);
    CHECK_FALSE(errBuf.has_value());
    CHECK_EQUAL(static_cast<int>(EngineError::BufferTooSmall), static_cast<int>(errBuf.error()));
    CHECK_EQUAL(0U, eng.cursor().value());
}

TEST(T026_LegacyDspAdapter, ImportedOfficial414ClipRendersRepeatableNonSilentPcm) {
    const std::string xml = readFixtureFile("song_official_414.xml");
    auto imported = importOfficialSongXml(xml);
    CHECK_TRUE(imported.has_value());
    CHECK_TRUE(imported->trackPatches.size() >= 1U);

    auto basePatch = translateImportedPatch(imported->trackPatches[0]);
    CHECK_TRUE(basePatch.has_value());
    CHECK_EQUAL(static_cast<int>(Waveform::Saw), static_cast<int>(basePatch->waveform()));

    // Apply clip-level override (env1Release=48 on Lead1 clip 0 per ADR A023).
    PatchOverride clipOverride{};
    clipOverride.releaseFrames = 48U;
    auto patch = applyPatchOverride(*basePatch, clipOverride).value();

    // Schedule Lead1 clip (track 0, clip 0) for 1 loop (24 ticks = 1 beat at 120 BPM = 0.5s = 22050 frames).
    const auto& clip0 = imported->project.tracks()[0].clips()[0];
    const auto* synthClip = std::get_if<SynthClip>(&clip0);
    CHECK_TRUE(synthClip != nullptr);

    auto player = rt::RtClipPlayer::create(
        synthClip->clip, ActivationId::create(1).value(), AbsoluteTick::create(0).value(), 16).value();

    const TimedEvent dummyTimed{AbsoluteTick::create(0).value(), EventKind::Off,
                                {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                Pitch::create(0).value(), Velocity::create(1).value()};
    std::vector<TimedEvent> timedBuf(64, dummyTimed);
    const std::array<int, 4> tickets = {5, 10, 10, 10}; // passes 50% fresh + latched notes
    auto sched = player.scheduleInto(
        AbsoluteTick::create(0).value(), AbsoluteTick::create(24).value(),
        tickets, timedBuf, SchedulingLimits{64, 16, 64});
    CHECK_TRUE(sched.has_value());
    CHECK_TRUE(sched->eventCount >= 4U);

    const auto rate = SampleRate::create(44100).value();
    const SampleClock clock{
        rate,
        BPM::create(120).value(),
        TicksPerQuarter::create(24).value(),
        AbsoluteTick::create(0).value(),
        SampleFrame::create(0).value()};

    const SampleEvent dummySample{SampleFrame::create(0).value(), EventKind::Off,
                                  {ActivationId::create(1).value(), NoteId::create(1).value(), AbsoluteTick::create(0).value()},
                                  Pitch::create(0).value(), Velocity::create(1).value()};
    std::vector<SampleEvent> sampleBuf(64, dummySample);
    auto mapped = rt::mapSampleEventsInto(
        clock, std::span<const TimedEvent>(timedBuf.data(), sched->eventCount), sampleBuf);
    CHECK_TRUE(mapped.has_value());
    CHECK_EQUAL(sched->eventCount, *mapped);

    // Render 2048 frames twice via two fresh engines and verify exact repeatability + non-silence.
    constexpr std::size_t kFrames = 2048;
    std::vector<SampleEvent> windowEvents;
    for (std::size_t i = 0; i < *mapped; ++i) {
        if (sampleBuf[i].frame.value() < kFrames) {
            windowEvents.push_back(sampleBuf[i]);
        }
    }
    CHECK_TRUE(windowEvents.size() >= 2U); // y=60 and y=48 at frame 0

    auto eng1 = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 8).value();
    auto eng2 = LegacyFixedPointVoiceEngine::create(rate, patch, SampleFrame::create(0).value(), 8).value();
    std::vector<float> pcm1(kFrames, 0.0f);
    std::vector<float> pcm2(kFrames, 0.0f);

    auto r1 = eng1.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(kFrames).value(), windowEvents, pcm1);
    auto r2 = eng2.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(kFrames).value(), windowEvents, pcm2);
    CHECK_TRUE(r1.has_value());
    CHECK_TRUE(r2.has_value());

    double sumSq = 0.0;
    float peak = 0.0f;
    for (std::size_t i = 0; i < kFrames; ++i) {
        CHECK_EQUAL(pcm1[i], pcm2[i]);
        CHECK_TRUE(std::isfinite(pcm1[i]));
        peak = std::max(peak, std::fabs(pcm1[i]));
        sumSq += static_cast<double>(pcm1[i]) * static_cast<double>(pcm1[i]);
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(kFrames));
    CHECK_TRUE(peak > 0.05f);
    CHECK_TRUE(peak <= 1.0f);
    CHECK_TRUE(rms > 0.01);
}

TEST(T026_LegacyDspAdapter, RejectsDuplicateOffOnReleasingVoiceInvalidEnumsAndExtremeSvfStability) {
    // Reject invalid Waveform / FilterKind enum values.
    auto badWf = PatchDefinition::create(static_cast<Waveform>(99), EnvelopeSpec{}, FilterSpec{}, 0.5f);
    CHECK_FALSE(badWf.has_value());
    CHECK_EQUAL(static_cast<int>(PatchError::UnsupportedWaveform), static_cast<int>(badWf.error()));
    auto badFlt = PatchDefinition::create(Waveform::Sine, EnvelopeSpec{},
                                          FilterSpec{static_cast<FilterKind>(99), 0.5f, 0.1f}, 0.5f);
    CHECK_FALSE(badFlt.has_value());

    // Duplicate Off on an already-releasing voice must reject atomically with DuplicateVoiceOff.
    auto patch = PatchDefinition::create(
        Waveform::Saw, EnvelopeSpec{4, 8, 0.8f, 32}, FilterSpec{FilterKind::LowPassSvf, 1.0f, 0.95f}, 1.0f).value();
    auto engine = LegacyFixedPointVoiceEngine::create(
        SampleRate::create(44100).value(), patch, SampleFrame::create(0).value(), 8).value();
    const std::array<SampleEvent, 2> onAndOff = {
        makeEvent(0, EventKind::On, 1, 60, 127),
        makeEvent(10, EventKind::Off, 1, 60, 127),
    };
    std::vector<float> buf(32, 0.0f);
    CHECK_TRUE(engine.renderBlock(SampleFrame::create(0).value(), SampleFrame::create(20).value(), onAndOff, buf).has_value());
    CHECK_EQUAL(1U, engine.activeVoiceCount()); // still releasing (releaseFrames = 32)

    const std::array<SampleEvent, 1> dupOff = {
        makeEvent(22, EventKind::Off, 1, 60, 127),
    };
    auto dupRes = engine.renderBlock(SampleFrame::create(20).value(), SampleFrame::create(30).value(), dupOff, buf);
    CHECK_FALSE(dupRes.has_value());
    CHECK_EQUAL(static_cast<int>(EngineError::DuplicateVoiceOff), static_cast<int>(dupRes.error()));
    CHECK_EQUAL(20U, engine.cursor().value()); // atomic rollback preserved cursor

    // Extreme SVF stability across pitches 0..127 with 8 simultaneous saturated voices.
    auto stressEng = LegacyFixedPointVoiceEngine::create(
        SampleRate::create(44100).value(), patch, SampleFrame::create(0).value(), 8).value();
    std::vector<SampleEvent> chord;
    const std::array<int, 8> extremePitches = {0, 12, 36, 60, 84, 108, 120, 127};
    for (std::size_t i = 0; i < extremePitches.size(); ++i) {
        chord.push_back(makeEvent(0, EventKind::On, static_cast<std::uint32_t>(i + 1), extremePitches[i], 127));
    }
    std::vector<float> stressOut(512, 0.0f);
    CHECK_TRUE(stressEng.renderBlock(
        SampleFrame::create(0).value(), SampleFrame::create(512).value(), chord, stressOut).has_value());
    for (float s : stressOut) {
        CHECK_TRUE(std::isfinite(s));
        CHECK_TRUE(s >= -1.0f && s <= 1.0f);
    }
}
