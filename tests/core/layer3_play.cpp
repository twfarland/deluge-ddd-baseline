// SPDX-License-Identifier: GPL-3.0-or-later
#include "cluster_sample_cache.hpp"
#include "fm_wavetable_engine.hpp"
#include "fx_mixer.hpp"
#include "project.hpp"
#include "sample_clock.hpp"
#include "sample_looper_engine.hpp"
#include "subtractive_engine.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace deluge::core;
using namespace deluge::audio;
using namespace deluge::adapters::media;

namespace {
void require(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
} // namespace

int main() {
    try {
        const auto sr = *SampleRate::create(44100);
        const auto f0 = *SampleFrame::create(0);
        const auto t0 = *AbsoluteTick::create(0);

        // 1. Build a 2-track Project (Synth + Kit) scheduled through zero-alloc RtProjectScheduler.
        const auto n1 = *Note::create(
            *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
            *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{});
        const auto n2 = *Note::create(
            *NoteId::create(2), *TickPosition::create(4), *Pitch::create(67),
            *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
        const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1, n2});
        const auto tr1 = *Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c1}});

        const auto kn = *Note::create(
            *NoteId::create(3), *TickPosition::create(0), *Pitch::create(36),
            *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{});
        const auto kr = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(4), std::array{kn});
        const auto kc = *KitClip::create(*ClipId::create(2), *TickDuration::create(8), std::array{kr});
        const auto tr2 = *Track::create(*TrackId::create(2), TrackKind::Kit, std::array<ClipDefinition, 1>{kc});
        const auto sec = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1), *ClipId::create(2)});
        const auto proj = *Project::create(std::array{tr1, tr2}, std::array{sec});

        auto sched = *RtProjectScheduler::create(proj, 8, 32);
        require(sched.startFromStopped(t0, *SectionId::create(0)).has_value(), "start RT scheduler");
        std::vector<TrackTimedEvent> schedBuf(32, TrackTimedEvent{
            *TrackId::create(1), *ClipId::create(1), std::nullopt,
            TimedEvent{t0, EventKind::Off, {*ActivationId::create(1), *NoteId::create(1), t0},
                       *Pitch::create(0), *Velocity::create(1)}});
        auto stepRes = sched.stepInto(t0, *AbsoluteTick::create(8), {}, schedBuf, {32, 8, 32});
        require(stepRes.has_value() && stepRes->eventCount >= 6, "schedule multi-track events");

        // Map Track 1 & Track 2 events to exact sample frames via SampleClock (120 BPM, 24 TPQN -> 918.75 frames/tick).
        const SampleClock clock{sr, *BPM::create(120), *TicksPerQuarter::create(24), t0, f0};
        std::vector<TimedEvent> tr1Ticks, tr2Ticks;
        for (std::size_t i = 0; i < stepRes->eventCount; ++i) {
            if (schedBuf[i].track == *TrackId::create(1)) tr1Ticks.push_back(schedBuf[i].event);
            else tr2Ticks.push_back(schedBuf[i].event);
        }
        auto tr1Samples = mapSampleEvents(clock, tr1Ticks, 32);
        auto tr2Samples = mapSampleEvents(clock, tr2Ticks, 32);
        require(tr1Samples.has_value() && tr2Samples.has_value(), "map sample events");

        // 2. Initialize all Layer 3 engines + ClusterSampleCache + AudioClipLooper + StereoMasterMixer.
        SubtractivePatchSpec subSpec{};
        subSpec.modRoutes[0] = {ModSource::Env2, ModDest::Cutoff, 0.35f};
        subSpec.modRoutes[1] = {ModSource::Lfo1, ModDest::Pan, 0.25f};
        subSpec.modRouteCount = 2;
        auto subEng = *SubtractiveVoiceEngine::create(sr, *SubtractivePatch::create(subSpec), 4, f0);
        auto fmEng = *OriginalFmVoiceEngine::create(sr, *OriginalFmPatch::create(OriginalFmPatchSpec{}), 4, f0);

        std::vector<float> wtTable(128);
        for (std::size_t i = 0; i < 64; ++i) {
            const double ph = static_cast<double>(i) / 64.0;
            wtTable[i] = static_cast<float>(std::sin(6.283185307179586 * ph));
            wtTable[64 + i] = static_cast<float>(2.0 * ph - 1.0);
        }
        auto wtEng = *WavetableVoiceEngine::create(
            sr, *WavetableAsset::create(2, 64, wtTable), *WavetablePatch::create(WavetablePatchSpec{}), 4, f0);

        auto cache = *ClusterSampleCache::create(128, 4);
        std::vector<float> kickWave(512);
        for (std::size_t i = 0; i < 512; ++i) {
            const double env = std::exp(-static_cast<double>(i) / 140.0);
            kickWave[i] = static_cast<float>(env * std::sin(6.283185307179586 * static_cast<double>(i) / 48.0));
        }
        const auto kickId = *media::AssetId::create(1);
        const media::SampleAssetMetadata kickMeta{kickId, sr, 1u, *SampleFrame::create(512)};
        require(cache.registerBackingAsset(kickMeta, kickWave).has_value(), "register kick sample");
        const std::array<MultisampleZone, 1> kitZones{
            MultisampleZone{36, 36, 36, kickMeta, SamplePlayMode::Once, 0, 512, 1.0f, 0.9f, 0.0f}
        };
        auto kitEng = *SampleVoiceEngine::create(sr, kitZones, 4, f0);

        auto loopRegion = *media::AudioClipRegion::create(*ClipId::create(9), kickMeta, f0, *SampleFrame::create(512), true, false);
        auto looper = *AudioClipLooper::create(loopRegion, 1.0f, 0.35f, 0.0f, f0);

        constexpr std::size_t kBlock = 128;
        constexpr std::size_t kBlocks = 16; // 2048 stereo frames
        auto mixer = *StereoMasterMixer::create(sr, kBlock, 1024, 128);
        require(mixer.modFx().setParams(ModFxParams{ModFxMode::Chorus, 0.9f, 0.4f, 0.2f, 0.3f}).has_value(), "chorus");

        auto capture = *BoundedAudioCaptureBuffer::create(kBlock * kBlocks);
        require(capture.beginCapture(*media::AssetId::create(99), sr).has_value(), "begin resample capture");

        std::vector<float> b1L(kBlock), b1R(kBlock), b2L(kBlock), b2R(kBlock), b3L(kBlock), b3R(kBlock),
                           b4L(kBlock), b4R(kBlock), b5L(kBlock), b5R(kBlock), outL(kBlock), outR(kBlock);
        const std::array<StereoBusInput, 5> buses{
            StereoBusInput{b1L, b1R, 0.45f, -0.3f, 0.2f, 0.25f},
            StereoBusInput{b2L, b2R, 0.35f, 0.3f, 0.2f, 0.2f},
            StereoBusInput{b3L, b3R, 0.35f, 0.0f, 0.15f, 0.25f},
            StereoBusInput{b4L, b4R, 0.65f, 0.0f, 0.05f, 0.1f},
            StereoBusInput{b5L, b5R, 0.3f, 0.1f, 0.1f, 0.15f}
        };

        double energyL = 0.0, energyR = 0.0;
        for (std::size_t blk = 0; blk < kBlocks; ++blk) {
            const auto bf = *SampleFrame::create(blk * kBlock);
            const auto ef = *SampleFrame::create((blk + 1u) * kBlock);
            std::vector<SampleEvent> s1, s2;
            for (const auto& e : *tr1Samples) if (e.frame.value() >= bf.value() && e.frame.value() < ef.value()) s1.push_back(e);
            for (const auto& e : *tr2Samples) if (e.frame.value() >= bf.value() && e.frame.value() < ef.value()) s2.push_back(e);

            require(subEng.renderStereoBlock(bf, ef, s1, {b1L, b1R}).has_value(), "subtractive block");
            require(fmEng.renderStereoBlock(bf, ef, s1, {b2L, b2R}).has_value(), "FM block");
            require(wtEng.renderStereoBlock(bf, ef, s1, {b3L, b3R}).has_value(), "wavetable block");
            require(kitEng.renderStereoBlock(bf, ef, s2, cache, {b4L, b4R}).has_value(), "kit sample block");
            require(looper.renderStereoBlock(bf, ef, cache, {b5L, b5R}).has_value(), "audio clip looper block");
            require(mixer.mixAndProcess(buses, {outL, outR}).has_value(), "stereo master mix");
            require(capture.appendMonoFrames(outL).has_value(), "resample master bus");

            for (std::size_t i = 0; i < kBlock; ++i) {
                require(std::isfinite(outL[i]) && outL[i] >= -1.0f && outL[i] <= 1.0f, "finite bounded L");
                require(std::isfinite(outR[i]) && outR[i] >= -1.0f && outR[i] <= 1.0f, "finite bounded R");
                energyL += static_cast<double>(outL[i]) * outL[i];
                energyR += static_cast<double>(outR[i]) * outR[i];
            }
        }
        auto resampledMeta = capture.finishCapture();
        require(resampledMeta.has_value() && resampledMeta->totalFrames.value() == kBlock * kBlocks, "finish resample");
        require(energyL > 1.0 && energyR > 1.0, "non-silent stereo mix");

        std::cout << "CoreLayer3Play: 5-bus stereo mix (Subtractive + FM + Wavetable + Multisample Kit + AudioClipLooper) + StereoFX/Mixer + Resample: "
                  << (kBlock * kBlocks) << " stereo frames, energyL=" << energyL << ", energyR=" << energyR << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
