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
    // Official 4.x dual-carrier + unison + LPF extensions (neutral defaults preserve existing tests)
    float carrier1Level{1.0f};
    std::int8_t carrier1Transpose{0};
    float carrier1DetuneCents{0.0f};
    float carrier2Level{0.0f};
    std::int8_t carrier2Transpose{0};
    float carrier2DetuneCents{0.0f};
    float carrier2Feedback{0.0f};
    std::uint8_t unisonNum{1u};
    float unisonDetuneCents{8.0f};
    float lpfCutoffNormalized{1.0f};
    float lpfResonanceNormalized{0.0f};
    float lfo1RateHz{2.0f};
    float lfo1ToMod1Index{0.0f};
    float lfo1ToPitchSemi{0.0f};
    float env2ToMod1Index{0.0f};
    float env2ToMod2Index{0.0f};
    float env2ToMod2Feedback{0.0f};
    float env1ToCarrier1Feedback{0.0f};
    bool curvedAttack{false};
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
    void setVoiceAllocationPolicy(VoiceAllocationPolicy p) noexcept { allocPolicy_ = p; }
    void setLiveModulatorIndex(float mod1Index, float mod2Index) noexcept;
    void setLiveFilter(float cutoffNormalized, float resonanceNormalized) noexcept;
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    using EnvStage = AdsrStage;
    using EnvState = AdsrState;
    struct VoiceSlot final {
        bool active{false};
        core::EventIdentity identity{
            *core::ActivationId::create(1),
            *core::NoteId::create(1),
            *core::AbsoluteTick::create(0)};
        core::Pitch pitch{*core::Pitch::create(60)};
        float velocityNorm{0.0f};
        double carrierPhase{0.0};
        double carrierDetPhase{0.0};
        double carrier2Phase{0.0};
        double mod1Phase{0.0};
        double mod2Phase{0.0};
        float carrierPrev{0.0f};
        float carrier2Prev{0.0f};
        float mod1Prev{0.0f};
        float mod2Prev{0.0f};
        float lpfState1{0.0f};
        float lpfState2{0.0f};
        EnvState ampEnv{};
        EnvState mod1Env{};
        EnvState mod2Env{};
    };

    OriginalFmVoiceEngine(core::SampleRate sr, OriginalFmPatch patch,
                          std::size_t maxVoices, core::SampleFrame origin);

    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;
    float stepVoiceSample(VoiceSlot& v, float maxHz, double invSr, float lfo1Val) noexcept;

    core::SampleRate sampleRate_;
    OriginalFmPatch patch_;
    core::SampleFrame cursor_;
    VoiceAllocationPolicy allocPolicy_{VoiceAllocationPolicy::Strict};
    double lfo1Phase_{0.0};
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
    void setVoiceAllocationPolicy(VoiceAllocationPolicy p) noexcept { allocPolicy_ = p; }
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    using EnvStage = AdsrStage;
    using EnvState = AdsrState;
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

    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;

    core::SampleRate sampleRate_;
    WavetableAsset asset_;
    WavetablePatch patch_;
    core::SampleFrame cursor_;
    VoiceAllocationPolicy allocPolicy_{VoiceAllocationPolicy::Strict};
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
};

} // namespace deluge::audio
