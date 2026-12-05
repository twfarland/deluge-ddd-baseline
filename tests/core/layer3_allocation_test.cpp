// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocation_observer.hpp"
#include "cluster_sample_cache.hpp"
#include "fm_wavetable_engine.hpp"
#include "fx_mixer.hpp"
#include "sample_looper_engine.hpp"
#include "subtractive_engine.hpp"
#include "CppUTest/TestHarness.h"
#include <array>
#include <cmath>
#include <vector>

#undef CHECK
#define CHECK(condition) CHECK_TRUE(condition)

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::media;

TEST_GROUP(Layer3ZeroAllocRt) {};

TEST(Layer3ZeroAllocRt, AllEnginesFxCacheLooperAndMixerPerformZeroSteadyStateAllocations) {
    const auto sr = *SampleRate::create(44100);
    const auto f0 = *SampleFrame::create(0);
    const auto f64 = *SampleFrame::create(64);

    // Non-RT setup for all Layer 3 engines, cache, looper, capture buffer, and master mixer.
    SubtractivePatchSpec subSpec{};
    subSpec.modRoutes[0] = {ModSource::Env2, ModDest::Cutoff, 0.4f};
    subSpec.modRoutes[1] = {ModSource::Lfo1, ModDest::Pan, 0.3f};
    subSpec.modRouteCount = 2;
    auto sub = *SubtractiveVoiceEngine::create(sr, *SubtractivePatch::create(subSpec), 4, f0);
    auto fm = *OriginalFmVoiceEngine::create(sr, *OriginalFmPatch::create(OriginalFmPatchSpec{}), 4, f0);

    std::vector<float> wtData(128, 0.0f);
    for (std::size_t i = 0; i < 64; ++i) {
        wtData[i] = static_cast<float>(std::sin(6.283185307179586 * static_cast<double>(i) / 64.0));
        wtData[64 + i] = static_cast<float>(2.0 * static_cast<double>(i) / 64.0 - 1.0);
    }
    auto wt = *WavetableVoiceEngine::create(
        sr, *WavetableAsset::create(2, 64, wtData), *WavetablePatch::create(WavetablePatchSpec{}), 4, f0);

    auto cache = *ClusterSampleCache::create(32, 2); // forces LRU eviction during RT read!
    const auto aid = *media::AssetId::create(1);
    const media::SampleAssetMetadata meta{aid, sr, 1u, *SampleFrame::create(128)};
    CHECK(cache.registerBackingAsset(meta, wtData).has_value());

    const std::array<MultisampleZone, 1> zones{
        MultisampleZone{0, 127, 60, meta, SamplePlayMode::Stretch, 0, 128, 0.75f, 1.0f, 0.0f}
    };
    auto sampler = *SampleVoiceEngine::create(sr, zones, 4, f0);

    auto region = *media::AudioClipRegion::create(*ClipId::create(1), meta, f0, *SampleFrame::create(128), true, false);
    auto looper = *AudioClipLooper::create(region, 1.0f, 1.0f, 0.0f, f0);

    auto capture = *BoundedAudioCaptureBuffer::create(128);
    CHECK(capture.beginCapture(*media::AssetId::create(2), sr).has_value());

    auto mixer = *StereoMasterMixer::create(sr, 64, 256, 64);
    CHECK(mixer.modFx().setParams(ModFxParams{ModFxMode::Chorus, 1.0f, 0.5f, 0.2f, 0.4f}).has_value());
    CHECK(mixer.stutterFx().engage(16).has_value());

    const EventIdentity id1{*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)};
    const std::array<SampleEvent, 1> events{
        SampleEvent{f0, EventKind::On, id1, *Pitch::create(60), *Velocity::create(100)}
    };

    std::vector<float> b1L(64), b1R(64), b2L(64), b2R(64), b3L(64), b3R(64),
                       b4L(64), b4R(64), b5L(64), b5R(64), outL(64), outR(64);
    const std::array<StereoBusInput, 5> buses{
        StereoBusInput{b1L, b1R, 0.5f, -0.3f, 0.2f, 0.2f},
        StereoBusInput{b2L, b2R, 0.5f, 0.3f, 0.2f, 0.2f},
        StereoBusInput{b3L, b3R, 0.5f, 0.0f, 0.1f, 0.3f},
        StereoBusInput{b4L, b4R, 0.6f, 0.0f, 0.1f, 0.1f},
        StereoBusInput{b5L, b5R, 0.5f, 0.0f, 0.0f, 0.1f}
    };

    bool okSub = false, okExpr = false, okFm = false, okWt = false,
         okSamp = false, okLoop = false, okMix = false, okCap = false;
    std::size_t observed = 999;
    bool hit = true;

    // Steady-state RT audio callback proof: fail on very first heap allocation (ordinal 1)!
    {
        allocation_observer::Scope guard(1);
        okSub = sub.renderStereoBlock(f0, f64, events, {b1L, b1R}).has_value();
        okExpr = sub.setVoiceExpression(id1, 0.7f, 0.8f);
        okFm = fm.renderStereoBlock(f0, f64, events, {b2L, b2R}).has_value();
        okWt = wt.renderStereoBlock(f0, f64, events, {b3L, b3R}).has_value();
        okSamp = sampler.renderStereoBlock(f0, f64, events, cache, {b4L, b4R}).has_value();
        okLoop = looper.renderStereoBlock(f0, f64, cache, {b5L, b5R}).has_value();
        okMix = mixer.mixAndProcess(buses, {outL, outR}).has_value();
        okCap = capture.appendMonoFrames(outL).has_value();
        observed = allocation_observer::observed;
        hit = allocation_observer::hit;
    }

    CHECK(okSub);
    CHECK(okExpr);
    CHECK(okFm);
    CHECK(okWt);
    CHECK(okSamp);
    CHECK(okLoop);
    CHECK(okMix);
    CHECK(okCap);
    CHECK_EQUAL(0, observed);
    CHECK(!hit);
}
