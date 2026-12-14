// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "adsr_envelope.hpp"
#include "patch.hpp"
#include "voice_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::audio {

struct StereoBufferView final {
    std::span<float> left;
    std::span<float> right;
};

enum class MultiModeFilterKind : std::uint8_t {
    Off = 0,
    LowPass = 1,
    HighPass = 2,
    BandPass = 3,
    Ladder24dB = 4,
    Ladder12dB = 5
};

struct OscillatorSpec final {
    Waveform waveform{Waveform::Saw};
    float pulseWidth{0.5f};        // [0.05, 0.95]
    std::int8_t transposeSemi{0};  // [-48, +48]
    float detuneCents{0.0f};       // [-50, +50]
    float level{1.0f};             // [0.0, 1.0]
    bool operator==(const OscillatorSpec&) const = default;
};

struct LfoSpec final {
    Waveform waveform{Waveform::Sine};
    float rateHz{2.0f}; // [0.01, 50.0]
    bool operator==(const LfoSpec&) const = default;
};

enum class ModSource : std::uint8_t {
    Env2 = 0,
    Lfo1 = 1,
    Lfo2 = 2,
    Velocity = 3,
    Aftertouch = 4,
    Slide = 5,
    Note = 6,
    Env1 = 7
};

enum class ModDest : std::uint8_t {
    PitchSemitones = 0,
    Osc2PitchSemitones = 1,
    OscMix = 2,
    Cutoff = 3,
    Resonance = 4,
    Volume = 5,
    Pan = 6,
    HpfCutoff = 7,
    HpfResonance = 8
};

struct ModRoute final {
    ModSource source;
    ModDest dest;
    float depth; // [-1.0, +1.0]
    bool operator==(const ModRoute&) const = default;
};

constexpr std::size_t kMaxModRoutes = 16;

struct SubtractivePatchSpec final {
    OscillatorSpec osc1{};
    OscillatorSpec osc2{Waveform::Square, 0.5f, 0, 7.0f, 0.5f};
    bool osc2Sync{false};
    float noiseLevel{0.0f}; // [0.0, 1.0]
    std::uint32_t noiseSeed{0x12345678u};
    EnvelopeSpec ampEnv{16, 48, 0.7f, 64};
    EnvelopeSpec modEnv{8, 64, 0.2f, 32};
    LfoSpec lfo1{Waveform::Sine, 1.5f};
    LfoSpec lfo2{Waveform::Triangle, 4.0f};
    MultiModeFilterKind filterKind{MultiModeFilterKind::LowPass};
    float cutoffNormalized{0.75f};    // [0.0, 1.0]
    float resonanceNormalized{0.15f}; // [0.0, 0.95]
    float pan{0.0f};                  // [-1.0, +1.0]
    float masterGain{0.7f};           // [0.0, 1.0]
    std::array<ModRoute, kMaxModRoutes> modRoutes{};
    std::size_t modRouteCount{0};
    // Official 4.1.4 synth extensions (neutral defaults preserve all existing presets/tests)
    float ringModMix{0.0f};             // [0.0, 1.0] Osc1 * Osc2 ring modulation blend
    std::uint8_t unisonNum{1u};         // [1, 8] unison voice count
    float unisonDetuneCents{0.0f};      // [0.0, 50.0] total detune spread
    float unisonStereoSpread{0.5f};     // [0.0, 1.0] stereo width of unison voices
    float portamentoSeconds{0.0f};      // [0.0, 4.0] pitch glide time
    float hpfCutoffNormalized{0.0f};    // [0.0, 1.0] 0.0 = bypassed; simultaneous dual HPF
    float hpfResonanceNormalized{0.0f}; // [0.0, 0.92]
    float filterDrive{0.0f};            // [0.0, 1.0] LPF drive saturation
    bool legatoMode{false};             // Official polyphonic="legato": glide pitch without retriggering ampEnv
    bool curvedAttack{false};           // Official curved attack & unity-at-64 velocity scaling
};

enum class SubtractivePatchError {
    InvalidParameter,
    TooManyModRoutes,
    UnsupportedEnum
};

class SubtractivePatch final {
public:
    static std::expected<SubtractivePatch, SubtractivePatchError> create(const SubtractivePatchSpec& spec);
    const SubtractivePatchSpec& spec() const noexcept { return spec_; }

private:
    explicit SubtractivePatch(const SubtractivePatchSpec& spec) noexcept : spec_(spec) {}
    SubtractivePatchSpec spec_;
};

// Official 4.x subtractive stereo voice engine:
// Pre-allocates voice pool + rollback snapshots in `create()`; steady-state
// `renderStereoBlock` and `setVoiceExpression` perform 0 dynamic heap allocations.
class SubtractiveVoiceEngine final {
public:
    static std::expected<SubtractiveVoiceEngine, EngineError> create(
        core::SampleRate sampleRate,
        SubtractivePatch patch,
        std::size_t maxVoices,
        core::SampleFrame origin);

    std::expected<RenderBlockResult, EngineError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        StereoBufferView stereoOut);

    // Steady-state RT expression update (0 allocations). Returns false if voice not found.
    bool setVoiceExpression(
        const core::EventIdentity& id,
        float aftertouch01,
        float slide01) noexcept;

    // Steady-state RT live filter cutoff/resonance update (0 allocations, clamped safely).
    void setLiveFilter(float cutoffNormalized, float resonanceNormalized) noexcept;
    void setLiveDualFilter(
        float lpfCutoff, float lpfResonance, float hpfCutoff, float hpfResonance) noexcept;
    void setLivePatchSpec(const SubtractivePatchSpec& spec) noexcept;
    const SubtractivePatchSpec& patchSpec() const noexcept { return patch_.spec(); }

    void reset(core::SampleFrame origin) noexcept;
    void setVoiceAllocationPolicy(VoiceAllocationPolicy p) noexcept { allocPolicy_ = p; }
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;
    std::size_t maxVoices() const noexcept { return voices_.size(); }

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
        core::Velocity velocity{*core::Velocity::create(100)};
        float velocityNorm{0.0f};
        float aftertouch{0.0f};
        float slide{0.5f};
        double osc1Phase{0.0};
        double osc2Phase{0.0};
        double lfo2Phase{0.0};
        double glideSemi{60.0};
        std::array<double, 8> unisonPhases{};
        EnvState ampEnv{};
        EnvState modEnv{};
        float svfIc1eq{0.0f};
        float svfIc2eq{0.0f};
        std::array<float, 4> ladderS{};
        float hpfIc1eq{0.0f};
        float hpfIc2eq{0.0f};
    };

    SubtractiveVoiceEngine(core::SampleRate sr, SubtractivePatch patch,
                           std::size_t maxVoices, core::SampleFrame origin);

    struct ModOffsets final {
        float pitch{0.0f};
        float osc2Pitch{0.0f};
        float oscMix{0.0f};
        float cutoff{0.0f};
        float resonance{0.0f};
        float hpfCutoff{0.0f};
        float hpfResonance{0.0f};
        float volume{0.0f};
        float pan{0.0f};
    };

    static float sampleWave(Waveform w, double phase01, float pulseWidth) noexcept;
    static float sampleWaveBlep(Waveform w, double phase01, double dt, float pulseWidth) noexcept;
    static float renderOsc1Unison(
        VoiceSlot& v, const SubtractivePatchSpec& spec, double semi1, double sr, float& outPanBias) noexcept;
    static ModOffsets evaluateModMatrix(
        const SubtractivePatchSpec& spec, const VoiceSlot& v,
        float env1, float env2, float lfo1Val, float lfo2Val) noexcept;
    static float stepFilter(
        const SubtractivePatchSpec& spec, VoiceSlot& v,
        float sig, float modCutoff, float modRes, double sr) noexcept;
    static float stepHpf(
        const SubtractivePatchSpec& spec, VoiceSlot& v,
        float sig, float modHpfCut, float modHpfRes, double sr) noexcept;
    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;
    void renderVoiceSample(
        VoiceSlot& v, const SubtractivePatchSpec& spec,
        float lfo1Val, double lfo2Inc, double sr, float& mixL, float& mixR) noexcept;

    core::SampleRate sampleRate_;
    SubtractivePatch patch_;
    core::SampleFrame cursor_;
    VoiceAllocationPolicy allocPolicy_{VoiceAllocationPolicy::Strict};
    double lfo1Phase_{0.0};
    double lastTriggeredSemi_{60.0};
    bool hasLastTriggeredSemi_{false};
    std::uint32_t rngState_{0x12345678u};
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
};

} // namespace deluge::audio
