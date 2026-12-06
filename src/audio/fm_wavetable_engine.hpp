// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "subtractive_engine.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::audio {

enum class FmWavetableError {
    InvalidParameter,
    InvalidWavetableDimensions,
    InvalidWavetableSample
};

// Original Official 4.x Deluge FM (Carrier + 2 Modulators, NOT community DX7).
struct FmModulatorSpec final {
    float ratio{1.0f};      // [0.125, 16.0]
    float index{1.0f};      // [0.0, 8.0]
    float feedback{0.0f};   // [0.0, 1.0]
    EnvelopeSpec env{8, 48, 0.4f, 32};
    bool operator==(const FmModulatorSpec&) const = default;
};

struct OriginalFmPatchSpec final {
    float carrierFeedback{0.0f}; // [0.0, 1.0]
    EnvelopeSpec ampEnv{16, 48, 0.7f, 64};
    FmModulatorSpec mod1{2.0f, 1.5f, 0.0f, {4, 32, 0.3f, 24}};
    FmModulatorSpec mod2{3.0f, 0.0f, 0.0f, {8, 64, 0.2f, 32}};
    bool mod2ToMod1{false}; // false: Mod1+Mod2->Carrier; true: Mod2->Mod1->Carrier
    float pan{0.0f};        // [-1.0, +1.0]
    float masterGain{0.7f}; // [0.0, 1.0]
};

class OriginalFmPatch final {
public:
    static std::expected<OriginalFmPatch, FmWavetableError> create(const OriginalFmPatchSpec& spec);
    const OriginalFmPatchSpec& spec() const noexcept { return spec_; }

private:
    explicit OriginalFmPatch(const OriginalFmPatchSpec& spec) noexcept : spec_(spec) {}
    OriginalFmPatchSpec spec_;
};

// Zero-allocation steady-state stereo original 4.x FM voice engine.
class OriginalFmVoiceEngine final {
public:
    static std::expected<OriginalFmVoiceEngine, EngineError> create(
        core::SampleRate sampleRate,
        OriginalFmPatch patch,
        std::size_t maxVoices,
        core::SampleFrame origin);

    std::expected<RenderBlockResult, EngineError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        StereoBufferView stereoOut);

    void reset(core::SampleFrame origin) noexcept;
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    enum class EnvStage : std::uint8_t { Idle = 0, Attack = 1, Decay = 2, Sustain = 3, Release = 4 };
    struct EnvState final {
        EnvStage stage{EnvStage::Idle};
        std::uint32_t stageFrame{0};
        float level{0.0f};
        float releaseStart{0.0f};
    };
    struct VoiceSlot final {
        bool active{false};
        core::EventIdentity identity{
            *core::ActivationId::create(1),
            *core::NoteId::create(1),
            *core::AbsoluteTick::create(0)};
        core::Pitch pitch{*core::Pitch::create(60)};
        float velocityNorm{0.0f};
        double carrierPhase{0.0};
        double mod1Phase{0.0};
        double mod2Phase{0.0};
        float carrierPrev{0.0f};
        float mod1Prev{0.0f};
        float mod2Prev{0.0f};
        EnvState ampEnv{};
        EnvState mod1Env{};
        EnvState mod2Env{};
    };

    OriginalFmVoiceEngine(core::SampleRate sr, OriginalFmPatch patch,
                          std::size_t maxVoices, core::SampleFrame origin);

    static float stepEnv(EnvState& st, const EnvelopeSpec& spec) noexcept;
    static void triggerRelease(EnvState& st, const EnvelopeSpec& spec) noexcept;
    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;
    float stepVoiceSample(VoiceSlot& v, double sr) noexcept;

    core::SampleRate sampleRate_;
    OriginalFmPatch patch_;
    core::SampleFrame cursor_;
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
};

// Immutable validated multi-frame wavetable asset (frameCount >= 1, tableSize >= 16).
class WavetableAsset final {
public:
    static std::expected<WavetableAsset, FmWavetableError> create(
        std::size_t frameCount,
        std::size_t tableSize,
        std::span<const float> samples);

    std::size_t frameCount() const noexcept { return frameCount_; }
    std::size_t tableSize() const noexcept { return tableSize_; }
    float sampleBilinear(double phase01, float morph01) const noexcept;

private:
    WavetableAsset(std::size_t frames, std::size_t size, std::vector<float> data)
        : frameCount_(frames), tableSize_(size), data_(std::move(data)) {}

    std::size_t frameCount_;
    std::size_t tableSize_;
    std::vector<float> data_;
};

struct WavetablePatchSpec final {
    float morphPosition{0.0f}; // [0.0, 1.0]
    float morphEnvDepth{0.0f}; // [-1.0, +1.0]
    EnvelopeSpec ampEnv{16, 48, 0.7f, 64};
    EnvelopeSpec morphEnv{16, 64, 0.5f, 48};
    float pan{0.0f};           // [-1.0, +1.0]
    float masterGain{0.7f};    // [0.0, 1.0]
};

class WavetablePatch final {
public:
    static std::expected<WavetablePatch, FmWavetableError> create(const WavetablePatchSpec& spec);
    const WavetablePatchSpec& spec() const noexcept { return spec_; }

private:
    explicit WavetablePatch(const WavetablePatchSpec& spec) noexcept : spec_(spec) {}
    WavetablePatchSpec spec_;
};

// Zero-allocation steady-state stereo Wavetable voice engine.
class WavetableVoiceEngine final {
public:
    static std::expected<WavetableVoiceEngine, EngineError> create(
        core::SampleRate sampleRate,
        WavetableAsset asset,
        WavetablePatch patch,
        std::size_t maxVoices,
        core::SampleFrame origin);

    std::expected<RenderBlockResult, EngineError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        StereoBufferView stereoOut);

    void reset(core::SampleFrame origin) noexcept;
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    enum class EnvStage : std::uint8_t { Idle = 0, Attack = 1, Decay = 2, Sustain = 3, Release = 4 };
    struct EnvState final {
        EnvStage stage{EnvStage::Idle};
        std::uint32_t stageFrame{0};
        float level{0.0f};
        float releaseStart{0.0f};
    };
    struct VoiceSlot final {
        bool active{false};
        core::EventIdentity identity{
            *core::ActivationId::create(1),
            *core::NoteId::create(1),
            *core::AbsoluteTick::create(0)};
        core::Pitch pitch{*core::Pitch::create(60)};
        float velocityNorm{0.0f};
        double phase{0.0};
        EnvState ampEnv{};
        EnvState morphEnv{};
    };

    WavetableVoiceEngine(core::SampleRate sr, WavetableAsset asset, WavetablePatch patch,
                         std::size_t maxVoices, core::SampleFrame origin);

    static float stepEnv(EnvState& st, const EnvelopeSpec& spec) noexcept;
    static void triggerRelease(EnvState& st, const EnvelopeSpec& spec) noexcept;
    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;

    core::SampleRate sampleRate_;
    WavetableAsset asset_;
    WavetablePatch patch_;
    core::SampleFrame cursor_;
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
};

} // namespace deluge::audio
