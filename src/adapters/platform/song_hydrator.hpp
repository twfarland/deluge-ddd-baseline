// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "arpeggiator.hpp"
#include "cluster_sample_cache.hpp"
#include "fm_wavetable_engine.hpp"
#include "fx_mixer.hpp"
#include "live_automation_arranger.hpp"
#include "musical_feel.hpp"
#include "official_voice_engine.hpp"
#include "official_xml_importer.hpp"
#include "project.hpp"
#include "sample_clock.hpp"
#include "sample_looper_engine.hpp"
#include "sd_safety.hpp"
#include "subtractive_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <variant>
#include <vector>

namespace deluge::adapters::platform {

class PlatformStorageBackend;
enum class ShellError;

enum class HydratedEngineKind : std::uint8_t {
    Subtractive = 0,
    Fm = 1,
    Wavetable = 2,
    SampleKit = 3
};

using TrackEngineVariant = std::variant<
    audio::SubtractiveVoiceEngine,
    audio::OriginalFmVoiceEngine,
    audio::WavetableVoiceEngine,
    audio::SampleVoiceEngine,
    audio::official::OfficialVoiceEngine>;

struct ActiveAudition final {
    bool active{false};
    std::uint8_t pitch{0};
    core::EventIdentity identity{
        *core::ActivationId::create(1), *core::NoteId::create(1), *core::AbsoluteTick::create(0)};
};

struct HydratedTrackSlot final {
    static constexpr std::size_t kHardwareBlockFrames = 128;
    static constexpr std::size_t kMaxActiveAuditions = 16;

    core::TrackId trackId{*core::TrackId::create(1)};
    HydratedEngineKind kind{HydratedEngineKind::Subtractive};
    TrackEngineVariant engine;
    float gain{0.55f};
    float pan{0.0f};
    float delaySend{0.12f};
    float reverbSend{0.18f};
    float sidechainSend{0.0f};
    float liveCutoff{0.72f};
    float liveResonance{0.18f};
    float liveHpfCutoff{0.0f};
    float liveHpfResonance{0.0f};
    bool muted{false};
    std::uint16_t stepMask16{0};
    std::vector<core::TimedEvent> tickEvents;
    std::vector<core::SampleEvent> sampleEvents;
    std::size_t tickCount{0};
    std::array<float, kHardwareBlockFrames> busL{};
    std::array<float, kHardwareBlockFrames> busR{};
    std::array<ActiveAudition, kMaxActiveAuditions> activeAuditions{};
    core::RtArpeggiator arpeggiator{};
    std::uint8_t midiChannel{0}; // 1..16 for TrackKind::Midi
    std::uint8_t cvChannel{0};   // 1..2 for TrackKind::Cv
    bool soloed{false};
    bool affectEntire{false};
    std::int8_t colourOffset{0};
    std::uint32_t loopLengthTicks{96};
    float liveFmMod1Index{0.0f};
    float liveFmMod2Index{0.0f};
    RtAutomationLane automation{};
    std::optional<audio::ToneAndGritFx> trackToneGrit{};
    std::optional<audio::StereoModFx> trackModFx{};
    std::optional<audio::StereoDelayFx> trackDelay{};
};

struct HydratedTracksResult final {
    std::vector<HydratedTrackSlot> tracks;
    std::vector<persistence::ImportedPatchSummary> resolvedPatches;
    std::size_t wavSamplesLoaded{0};
    std::size_t synthFallbackSamples{0};
};

// Non-RT song hydrator: maps authored Project tracks + Official 4.x patch summaries +
// optional WAV storage into pre-allocated Layer 3 DSP voice engines and sample cache entries.
std::expected<HydratedTracksResult, ShellError> hydrateProjectTracks(
    const core::Project& project,
    std::vector<persistence::ImportedPatchSummary> trackPatches,
    core::SampleRate sampleRate,
    const SdPathPolicy& sdPolicy,
    const PlatformStorageBackend* sampleStorage,
    media::ClusterSampleCache& sampleCache,
    std::uint16_t bpm = 120u);

} // namespace deluge::adapters::platform
