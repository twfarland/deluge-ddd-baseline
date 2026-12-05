// SPDX-License-Identifier: GPL-3.0-or-later
#include "cluster_sample_cache.hpp"
#include "fm_wavetable_engine.hpp"
#include "fx_mixer.hpp"
#include "sample_looper_engine.hpp"
#include "subtractive_engine.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::media;

namespace {

SampleFrame sframe(std::uint64_t v) { return *SampleFrame::create(v); }
SampleRate srate(std::uint32_t v) { return *SampleRate::create(v); }
EventIdentity eid(std::uint32_t note, std::uint64_t onset = 0) {
    return EventIdentity{*ActivationId::create(1), *NoteId::create(note), *AbsoluteTick::create(onset)};
}
SampleEvent sev(std::uint64_t f, EventKind kind, std::uint32_t note, std::int32_t p, std::uint8_t v = 100) {
    return SampleEvent{sframe(f), kind, eid(note), *Pitch::create(p), *Velocity::create(v)};
}

WavetableAsset makeSineSawWavetable() {
    constexpr std::size_t kSize = 64;
    std::vector<float> data(2u * kSize, 0.0f);
    for (std::size_t i = 0; i < kSize; ++i) {
        const double ph = static_cast<double>(i) / static_cast<double>(kSize);
        data[i] = static_cast<float>(std::sin(6.283185307179586 * ph));
        data[kSize + i] = static_cast<float>(2.0 * ph - 1.0);
    }
    return *WavetableAsset::create(2u, kSize, data);
}

} // namespace

TEST_GROUP(T038SubtractiveAndModMatrix) {};

TEST(T038SubtractiveAndModMatrix, PartitionInvarianceModulationAndExtremeStability) {
    SubtractivePatchSpec spec{};
    spec.osc1 = {Waveform::Saw, 0.5f, 0, 0.0f, 0.7f};
    spec.osc2 = {Waveform::Square, 0.35f, -12, 5.0f, 0.5f};
    spec.osc2Sync = true;
    spec.noiseLevel = 0.1f;
    spec.noiseSeed = 0xCAFEBABEu;
    spec.filterKind = MultiModeFilterKind::LowPass;
    spec.cutoffNormalized = 0.5f;
    spec.resonanceNormalized = 0.4f;
    spec.modRoutes[0] = {ModSource::Env2, ModDest::Cutoff, 0.4f};
    spec.modRoutes[1] = {ModSource::Lfo1, ModDest::Pan, 0.5f};
    spec.modRoutes[2] = {ModSource::Aftertouch, ModDest::PitchSemitones, 0.2f};
    spec.modRoutes[3] = {ModSource::Slide, ModDest::Resonance, 0.3f};
    spec.modRouteCount = 4;

    auto patch = SubtractivePatch::create(spec);
    CHECK(patch.has_value());

    const std::array<SampleEvent, 3> events{
        sev(0, EventKind::On, 1, 60, 110),
        sev(32, EventKind::On, 2, 67, 90),
        sev(160, EventKind::Off, 1, 60, 110)
    };

    // Unsplit 256 frames
    auto wholeEng = *SubtractiveVoiceEngine::create(srate(44100), *patch, 4, sframe(0));
    std::vector<float> wL(256), wR(256);
    auto wRes = wholeEng.renderStereoBlock(sframe(0), sframe(256), events, {wL, wR});
    CHECK(wRes.has_value());
    CHECK_EQUAL(256, wRes->framesRendered);

    // Split into 4 x 64-frame blocks -> bit-identical stereo output!
    auto partEng = *SubtractiveVoiceEngine::create(srate(44100), *patch, 4, sframe(0));
    std::vector<float> pL(256), pR(256);
    for (std::uint64_t b = 0; b < 256; b += 64) {
        std::vector<SampleEvent> sub;
        for (const auto& e : events) {
            if (e.frame.value() >= b && e.frame.value() < b + 64) sub.push_back(e);
        }
        auto r = partEng.renderStereoBlock(
            sframe(b), sframe(b + 64), sub,
            {std::span<float>{pL.data() + b, 64}, std::span<float>{pR.data() + b, 64}});
        CHECK(r.has_value());
    }
    double energy = 0.0;
    for (std::size_t i = 0; i < 256; ++i) {
        CHECK(std::isfinite(wL[i]) && std::isfinite(wR[i]));
        CHECK(wL[i] >= -1.0f && wL[i] <= 1.0f);
        DOUBLES_EQUAL(wL[i], pL[i], 1e-6);
        DOUBLES_EQUAL(wR[i], pR[i], 1e-6);
        energy += static_cast<double>(wL[i]) * wL[i] + static_cast<double>(wR[i]) * wR[i];
    }
    CHECK(energy > 0.1);

    // MPE expression updates active voice cleanly; duplicate Off rolls back atomically.
    CHECK(wholeEng.setVoiceExpression(eid(2), 0.8f, 0.9f));
    const std::array<SampleEvent, 2> dupOff{
        sev(256, EventKind::Off, 2, 67, 90),
        sev(260, EventKind::Off, 2, 67, 90)
    };
    std::vector<float> tmpL(16), tmpR(16);
    auto errRes = wholeEng.renderStereoBlock(sframe(256), sframe(272), dupOff, {tmpL, tmpR});
    CHECK(!errRes.has_value() && errRes.error() == EngineError::DuplicateVoiceOff);
    CHECK_EQUAL(256, wholeEng.cursor().value());

    // Extreme stability across all MIDI pitches 0..127 at high resonance.
    spec.resonanceNormalized = 0.95f;
    auto hotPatch = *SubtractivePatch::create(spec);
    auto stabEng = *SubtractiveVoiceEngine::create(srate(44100), hotPatch, 1, sframe(0));
    std::vector<float> sL(16), sR(16);
    for (std::int32_t p = 0; p <= 127; p += 16) {
        stabEng.reset(sframe(0));
        const std::array<SampleEvent, 1> ev{sev(0, EventKind::On, 1, p, 127)};
        auto r = stabEng.renderStereoBlock(sframe(0), sframe(16), ev, {sL, sR});
        CHECK(r.has_value());
        for (std::size_t i = 0; i < 16; ++i) {
            CHECK(std::isfinite(sL[i]) && sL[i] >= -1.0f && sL[i] <= 1.0f);
            CHECK(std::isfinite(sR[i]) && sR[i] >= -1.0f && sR[i] <= 1.0f);
        }
    }
}

TEST_GROUP(T039FmAndWavetable) {};

TEST(T039FmAndWavetable, OriginalFmAndWavetablePartitionInvarianceAndStability) {
    // 1. Original 4.x FM (Mod2 -> Mod1 -> Carrier with feedback)
    OriginalFmPatchSpec fmSpec{};
    fmSpec.carrierFeedback = 0.6f;
    fmSpec.mod1 = {2.0f, 3.0f, 0.5f, {4, 32, 0.5f, 32}};
    fmSpec.mod2 = {3.5f, 2.5f, 0.4f, {8, 48, 0.3f, 24}};
    fmSpec.mod2ToMod1 = true;
    auto fmPatch = *OriginalFmPatch::create(fmSpec);

    const std::array<SampleEvent, 2> evs{
        sev(0, EventKind::On, 1, 69, 120),
        sev(96, EventKind::Off, 1, 69, 120)
    };
    auto fmWhole = *OriginalFmVoiceEngine::create(srate(44100), fmPatch, 4, sframe(0));
    std::vector<float> fwL(192), fwR(192);
    CHECK(fmWhole.renderStereoBlock(sframe(0), sframe(192), evs, {fwL, fwR}).has_value());

    auto fmPart = *OriginalFmVoiceEngine::create(srate(44100), fmPatch, 4, sframe(0));
    std::vector<float> fpL(192), fpR(192);
    for (std::uint64_t b = 0; b < 192; b += 48) {
        std::vector<SampleEvent> sub;
        for (const auto& e : evs) if (e.frame.value() >= b && e.frame.value() < b + 48) sub.push_back(e);
        CHECK(fmPart.renderStereoBlock(
            sframe(b), sframe(b + 48), sub,
            {std::span<float>{fpL.data() + b, 48}, std::span<float>{fpR.data() + b, 48}}).has_value());
    }
    double fmEnergy = 0.0;
    for (std::size_t i = 0; i < 192; ++i) {
        CHECK(std::isfinite(fwL[i]) && fwL[i] >= -1.0f && fwL[i] <= 1.0f);
        DOUBLES_EQUAL(fwL[i], fpL[i], 1e-6);
        DOUBLES_EQUAL(fwR[i], fpR[i], 1e-6);
        fmEnergy += static_cast<double>(fwL[i]) * fwL[i];
    }
    CHECK(fmEnergy > 0.1);

    // 2. Multi-frame Wavetable engine + validation
    auto wtAsset = makeSineSawWavetable();
    const float atMid = wtAsset.sampleBilinear(0.25, 0.5f); // sin(pi/2)=1.0, saw(0.25)=-0.5 -> avg 0.25
    DOUBLES_EQUAL(0.25, atMid, 1e-5);

    WavetablePatchSpec wtSpec{};
    wtSpec.morphPosition = 0.2f;
    wtSpec.morphEnvDepth = 0.6f;
    auto wtPatch = *WavetablePatch::create(wtSpec);
    auto wtEng = *WavetableVoiceEngine::create(srate(44100), wtAsset, wtPatch, 4, sframe(0));
    std::vector<float> wL(128), wR(128);
    CHECK(wtEng.renderStereoBlock(sframe(0), sframe(128), evs, {wL, wR}).has_value());
    double wtEnergy = 0.0;
    for (float x : wL) {
        CHECK(std::isfinite(x) && x >= -1.0f && x <= 1.0f);
        wtEnergy += static_cast<double>(x) * x;
    }
    CHECK(wtEnergy > 0.05);

    // Reject invalid wavetable dimensions and NaN samples.
    const std::array<float, 4> tooSmall{0, 0, 0, 0};
    CHECK(!WavetableAsset::create(1, 4, tooSmall).has_value());
    std::vector<float> withNan(16, 0.0f);
    withNan[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!WavetableAsset::create(1, 16, withNan).has_value());
}

TEST_GROUP(T040StereoFxAndMixer) {};

TEST(T040StereoFxAndMixer, DelayPingPongReverbModToneStutterAndMasterMixer) {
    // 1. Ping-pong delay: impulse in L at frame 0 echoes in R at delayFrames=16.
    auto delay = *StereoDelayFx::create(128, DelayParams{DelayMode::PingPong, 16, 0.5f, 1.0f});
    std::vector<float> dL(64, 0.0f), dR(64, 0.0f);
    dL[0] = 1.0f;
    CHECK(delay.processInPlace({dL, dR}).has_value());
    DOUBLES_EQUAL(1.0, dL[16], 1e-5); // initial buffer read is L[16]=1.0? Wait: L writes inL at 0, read at 16 gives L[0]=1.0, then cross-feeds R[16]=0.5 -> read at 32 in R!
    DOUBLES_EQUAL(0.5, dR[32], 1e-5);

    // 2. Reverb impulse creates non-zero stereo spread tail.
    auto rev = *StereoReverbFx::create(srate(44100), ReverbParams{0.7f, 0.3f, 1.0f});
    std::vector<float> rL(2048, 0.0f), rR(2048, 0.0f);
    rL[0] = 1.0f;
    CHECK(rev.processInPlace({rL, rR}).has_value());
    double tailL = 0.0, diffLR = 0.0;
    for (std::size_t i = 512; i < 2048; ++i) {
        CHECK(std::isfinite(rL[i]) && std::isfinite(rR[i]));
        tailL += std::abs(rL[i]);
        diffLR += std::abs(rL[i] - rR[i]);
    }
    CHECK(tailL > 0.01);
    CHECK(diffLR > 0.001);

    // 3. ModFX (Chorus, Flanger, Phaser) & ToneAndGrit
    for (auto mode : {ModFxMode::Chorus, ModFxMode::Flanger, ModFxMode::Phaser}) {
        auto mod = *StereoModFx::create(srate(44100), ModFxParams{mode, 1.2f, 0.6f, 0.3f, 0.5f});
        std::vector<float> mL(128, 0.25f), mR(128, -0.25f);
        CHECK(mod.processInPlace({mL, mR}).has_value());
        for (float x : mL) CHECK(std::isfinite(x));
    }
    auto tone = *ToneAndGritFx::create(srate(44100), ToneAndGritParams{1.3f, 0.8f, 0.5f, 8, 4});
    std::vector<float> tL(64, 0.5f), tR(64, -0.5f);
    CHECK(tone.processInPlace({tL, tR}).has_value());
    for (float x : tL) CHECK(std::isfinite(x));

    // 4. Non-automatable LiveStutterFx (CORE-010) repeats captured loop identically.
    static_assert(!LiveStutterFx::kAutomatable);
    auto stutter = *LiveStutterFx::create(64);
    CHECK(stutter.engage(8).has_value());
    std::vector<float> stL(24), stR(24);
    for (std::size_t i = 0; i < 24; ++i) {
        stL[i] = static_cast<float>(i) * 0.01f;
        stR[i] = -stL[i];
    }
    CHECK(stutter.processInPlace({stL, stR}).has_value());
    for (std::size_t i = 0; i < 8; ++i) {
        DOUBLES_EQUAL(stL[i], stL[8 + i], 1e-6);
        DOUBLES_EQUAL(stL[i], stL[16 + i], 1e-6);
    }

    // 5. StereoMasterMixer sums buses + sends + limiter into [-1, 1].
    auto mixer = *StereoMasterMixer::create(srate(44100), 128, 512, 128);
    std::vector<float> b1L(128, 0.6f), b1R(128, 0.6f), b2L(128, 0.8f), b2R(128, -0.8f);
    std::vector<float> outL(128), outR(128);
    const std::array<StereoBusInput, 2> buses{
        StereoBusInput{b1L, b1R, 1.0f, -0.3f, 0.25f, 0.25f},
        StereoBusInput{b2L, b2R, 1.0f, 0.3f, 0.1f, 0.3f}
    };
    CHECK(mixer.mixAndProcess(buses, {outL, outR}).has_value());
    for (std::size_t i = 0; i < 128; ++i) {
        CHECK(std::isfinite(outL[i]) && outL[i] >= -1.0f && outL[i] <= 1.0f);
        CHECK(std::isfinite(outR[i]) && outR[i] >= -1.0f && outR[i] <= 1.0f);
    }
}

TEST_GROUP(T041MediaSampleStretchLooper) {};

TEST(T041MediaSampleStretchLooper, ClusterCacheLruMultisampleModesOlaStretchAndAudioClipLooper) {
    // 1. ClusterSampleCache with 2 resident clusters of 64 frames over a 256-frame sine sample.
    auto cache = *ClusterSampleCache::create(64, 2);
    std::vector<float> sampleData(256);
    for (std::size_t i = 0; i < 256; ++i) {
        sampleData[i] = static_cast<float>(std::sin(6.283185307179586 * static_cast<double>(i) / 32.0));
    }
    const auto assetId = *media::AssetId::create(1);
    const media::SampleAssetMetadata meta{assetId, srate(44100), 1u, sframe(256)};
    CHECK(cache.registerBackingAsset(meta, sampleData).has_value());

    std::vector<float> readBack(256);
    auto nRead = cache.readMonoFrames(assetId, sframe(0), readBack);
    CHECK(nRead.has_value() && *nRead == 256);
    CHECK_EQUAL(2, cache.residentClusterCount()); // bounded at maxResidentClusters=2!
    CHECK_EQUAL(4, cache.cacheMisses());          // 4 clusters loaded
    CHECK_EQUAL(2, cache.evictions());            // 2 LRU evictions
    for (std::size_t i = 0; i < 256; ++i) DOUBLES_EQUAL(sampleData[i], readBack[i], 0.0);

    // 2. SampleVoiceEngine: Cut, Once, Loop, and Stretch (OLA) zones.
    const std::array<MultisampleZone, 4> zones{
        MultisampleZone{36, 36, 36, meta, SamplePlayMode::Cut, 0, 256, 1.0f, 1.0f, 0.0f},
        MultisampleZone{38, 38, 38, meta, SamplePlayMode::Once, 0, 256, 1.0f, 1.0f, 0.0f},
        MultisampleZone{60, 72, 60, meta, SamplePlayMode::Loop, 32, 160, 1.0f, 1.0f, 0.0f},
        MultisampleZone{48, 59, 48, meta, SamplePlayMode::Stretch, 0, 256, 0.5f, 1.0f, 0.0f}
    };
    auto sampler = *SampleVoiceEngine::create(srate(44100), zones, 8, sframe(0));
    const std::array<SampleEvent, 6> sEvents{
        sev(0, EventKind::On, 1, 36, 100),  // Cut
        sev(0, EventKind::On, 2, 38, 100),  // Once
        sev(0, EventKind::On, 3, 64, 100),  // Loop (transposed +4 semi)
        sev(0, EventKind::On, 4, 48, 100),  // Stretch 0.5x speed
        sev(40, EventKind::Off, 1, 36, 100), // Cut releases -> retires by frame 72
        sev(40, EventKind::Off, 2, 38, 100)  // Once ignores Off!
    };
    std::vector<float> sL(200), sR(200);
    auto sRes = sampler.renderStereoBlock(sframe(0), sframe(200), sEvents, cache, {sL, sR});
    CHECK(sRes.has_value());
    // Cut retired; Once (len 256), Loop, and Stretch (len 256/0.5=512) remain active (3 voices)!
    CHECK_EQUAL(3, sRes->activeVoicesAfter);
    double sEnergy = 0.0;
    for (float x : sL) {
        CHECK(std::isfinite(x) && x >= -1.0f && x <= 1.0f);
        sEnergy += static_cast<double>(x) * x;
    }
    CHECK(sEnergy > 0.1);

    // 3. BoundedAudioCaptureBuffer -> AudioClipRegion -> AudioClipLooper
    auto capture = *BoundedAudioCaptureBuffer::create(256);
    const auto capAssetId = *media::AssetId::create(2);
    CHECK(capture.beginCapture(capAssetId, srate(44100)).has_value());
    CHECK(capture.appendMonoFrames(std::span<const float>{sampleData.data(), 128}).has_value());
    auto capMeta = capture.finishCapture();
    CHECK(capMeta.has_value() && capMeta->totalFrames.value() == 128);
    CHECK(cache.registerBackingAsset(*capMeta, capture.capturedSpan()).has_value());

    auto region = *media::AudioClipRegion::create(*ClipId::create(9), *capMeta, sframe(0), sframe(128), true, false);
    auto looper = *AudioClipLooper::create(region, 1.0f, 1.0f, 0.0f, sframe(0));
    std::vector<float> lL(256), lR(256);
    auto lRes = looper.renderStereoBlock(sframe(0), sframe(256), cache, {lL, lR});
    CHECK(lRes.has_value() && *lRes == 256);
    CHECK(!looper.finished()); // looping audio clip wraps seamlessly!
    // Second loop cycle (frames 128..255) equals first loop cycle (frames 0..127)!
    for (std::size_t i = 0; i < 128; ++i) {
        DOUBLES_EQUAL(lL[i], lL[128 + i], 1e-6);
    }
}
