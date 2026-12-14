// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "media_boundary.hpp"
#include "subtractive_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::audio {

// Official 4.x sample playback modes honoring P004 CUT vs sustain semantics.
enum class SamplePlayMode : std::uint8_t {
    Cut = 0,     // Releases on Off (short fade-out)
    Once = 1,    // One-shot to sample end (ignores Off)
    Loop = 2,    // Loops [loopStart, loopEnd) until Off
    Stretch = 3  // Deterministic OLA time-stretch decoupling speed from pitch
};

struct MultisampleZone final {
    std::int32_t minPitch{0};
    std::int32_t maxPitch{127};
    std::int32_t rootPitch{60};
    core::media::SampleAssetMetadata asset{
        *core::media::AssetId::create(1),
        *core::SampleRate::create(44100),
        1u,
        *core::SampleFrame::create(1)};
    SamplePlayMode mode{SamplePlayMode::Cut};
    std::uint64_t loopStart{0};
    std::uint64_t loopEnd{0};   // 0 = asset.totalFrames
    float stretchRatio{1.0f};   // [0.25, 4.0] used in Stretch mode
    float gain{1.0f};           // [0.0, 2.0]
    float pan{0.0f};            // [-1.0, +1.0]
    // Official 4.1.4 per-zone sample slicing, reverse, transpose & Kit choke groups
    std::uint64_t sampleStart{0}; // [0, sampleEnd)
    std::uint64_t sampleEnd{0};   // 0 = asset.totalFrames
    bool reversed{false};
    std::int8_t transposeSemi{0};
    std::uint8_t chokeGroup{0};   // 0 = none, 1..15 = mutually exclusive choke group (e.g. hi-hats)
    float centsOffset{0.0f};      // [-50, +50] fine tuning
    float lpfCutoffNormalized{1.0f}; // [0.0, 1.0] 1.0 = wide open
    float hpfCutoffNormalized{0.0f}; // [0.0, 1.0] 0.0 = bypassed
    bool officialVelocityUnity64{false}; // Official Deluge velocity->volume curve (vel=64 => 1.0x unity)
};

// Pure Official 4.1.4 equal-division Sample Slicer (splits a sample into N pad zones).
std::vector<MultisampleZone> sliceSampleEqually(
    const core::media::SampleAssetMetadata& asset,
    std::size_t numSlices,
    std::int32_t basePitch = 36,
    SamplePlayMode mode = SamplePlayMode::Cut);

enum class SampleEngineError {
    InvalidZone,
    InvalidCapacity,
    InvalidSampleRate,
    MediaFailure,
    EngineFailure
};

// Zero-allocation steady-state Multisample & Kit Sample Voice Engine with deterministic OLA stretch.
// Reads sample frames exclusively through core::media::SampleFrameReader (no filesystem/SD globals).
class SampleVoiceEngine final {
public:
    static std::expected<SampleVoiceEngine, SampleEngineError> create(
        core::SampleRate sampleRate,
        std::span<const MultisampleZone> zones,
        std::size_t maxVoices,
        core::SampleFrame origin);

    // Steady-state RT stereo render: 0 dynamic heap allocations.
    std::expected<RenderBlockResult, EngineError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        const core::media::SampleFrameReader& reader,
        StereoBufferView stereoOut);

    void reset(core::SampleFrame origin) noexcept;
    void setVoiceAllocationPolicy(VoiceAllocationPolicy p) noexcept { allocPolicy_ = p; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    static constexpr std::size_t kOlaGrainSize = 128;
    static constexpr std::size_t kOlaHopSize = 64; // 50% Hann overlap -> unity COLA gain!

    struct VoiceSlot final {
        bool active{false};
        bool releasing{false};
        std::size_t zoneIndex{0};
        core::EventIdentity identity{
            *core::ActivationId::create(1),
            *core::NoteId::create(1),
            *core::AbsoluteTick::create(0)};
        core::Pitch pitch{*core::Pitch::create(60)};
        float velocityNorm{0.0f};
        double readPos{0.0};
        double pitchStep{1.0};
        float releaseGain{1.0f};
        float lpState{0.0f};
        float hpPrevIn{0.0f};
        float hpPrevOut{0.0f};
        // OLA time-stretch grain state (2 overlapping Hann-windowed grains)
        double stretchAnchor{0.0};
        double grainPosA{0.0};
        double grainPosB{0.0};
        std::size_t grainPhaseA{0};
        std::size_t grainPhaseB{kOlaHopSize};
    };

    SampleVoiceEngine(core::SampleRate sr, std::vector<MultisampleZone> zones,
                      std::size_t maxVoices, core::SampleFrame origin);

    static float readLinear(
        const core::media::SampleFrameReader& reader,
        const MultisampleZone& zone,
        double pos) noexcept;
    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev, double sr) noexcept;
    void stepVoiceSample(
        VoiceSlot& v, const core::media::SampleFrameReader& reader,
        float& mixL, float& mixR) noexcept;

    core::SampleRate sampleRate_;
    std::vector<MultisampleZone> zones_;
    core::SampleFrame cursor_;
    VoiceAllocationPolicy allocPolicy_{VoiceAllocationPolicy::Strict};
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
    std::array<float, kOlaGrainSize> hannWindow_{};
};

// Synchronized AudioClipRegion looper (supports looping and deterministic OLA time-stretch).
// Performs 0 dynamic heap allocations during steady-state `renderStereoBlock`.
class AudioClipLooper final {
public:
    static std::expected<AudioClipLooper, SampleEngineError> create(
        core::media::AudioClipRegion region,
        float stretchRatio,
        float gain,
        float pan,
        core::SampleFrame origin);

    std::expected<std::size_t, core::media::MediaError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        const core::media::SampleFrameReader& reader,
        StereoBufferView stereoOut) noexcept;

    void reset(core::SampleFrame origin) noexcept;
    core::SampleFrame cursor() const noexcept { return cursor_; }
    bool finished() const noexcept { return finished_; }

private:
    AudioClipLooper(core::media::AudioClipRegion region, float stretchRatio,
                    float gain, float pan, core::SampleFrame origin) noexcept;

    core::media::AudioClipRegion region_;
    float stretchRatio_;
    float gain_;
    float pan_;
    core::SampleFrame cursor_;
    double playPos_{0.0};
    bool finished_{false};
};

} // namespace deluge::audio
