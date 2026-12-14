// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "subtractive_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::audio {

enum class FxError {
    InvalidSampleRate,
    InvalidCapacity,
    InvalidParameter,
    BufferMismatch
};

// --- 1. Stereo Delay (Digital / Analog / Ping-Pong) ---

enum class DelayMode : std::uint8_t { Digital = 0, Analog = 1, PingPong = 2, AnalogPingPong = 3 };

struct DelayParams final {
    DelayMode mode{DelayMode::Digital};
    std::size_t delayFrames{441};
    float feedback{0.35f}; // [0.0, 0.95]
    float mix{0.25f};      // [0.0, 1.0]
    bool preserveDry{false}; // Official Deluge track delay keeps 100% dry + feedback-scaled echoes
    bool operator==(const DelayParams&) const = default;
};

class StereoDelayFx final {
public:
    static std::expected<StereoDelayFx, FxError> create(std::size_t maxDelayFrames, DelayParams params);
    std::expected<void, FxError> setParams(DelayParams params) noexcept;
    std::expected<void, FxError> processInPlace(StereoBufferView io) noexcept;
    void reset() noexcept;
    std::size_t maxDelayFrames() const noexcept { return bufL_.size(); }
    const DelayParams& params() const noexcept { return params_; }

private:
    StereoDelayFx(std::size_t maxDelay, DelayParams params);
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    std::size_t writePos_{0};
    float lpStateL_{0.0f};
    float lpStateR_{0.0f};
    DelayParams params_;
};

// --- 2. Stereo Mod FX (Chorus / Flanger / Phaser) ---

enum class ModFxMode : std::uint8_t { Off = 0, Chorus = 1, Flanger = 2, Phaser = 3 };

struct ModFxParams final {
    ModFxMode mode{ModFxMode::Off};
    float rateHz{0.8f};    // [0.05, 10.0]
    float depth{0.5f};     // [0.0, 1.0]
    float feedback{0.2f};  // [0.0, 0.85]
    float mix{0.5f};       // [0.0, 1.0]
    bool operator==(const ModFxParams&) const = default;
};

class StereoModFx final {
public:
    static std::expected<StereoModFx, FxError> create(core::SampleRate sampleRate, ModFxParams params);
    std::expected<void, FxError> setParams(ModFxParams params) noexcept;
    std::expected<void, FxError> processInPlace(StereoBufferView io) noexcept;
    void reset() noexcept;
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }

private:
    StereoModFx(core::SampleRate sr, ModFxParams params);
    core::SampleRate sampleRate_;
    ModFxParams params_;
    std::vector<float> delayL_;
    std::vector<float> delayR_;
    std::size_t writePos_{0};
    double lfoPhase_{0.0};
    std::array<float, 4> apL_{};
    std::array<float, 4> apR_{};
    float phaserFbL_{0.0f};
    float phaserFbR_{0.0f};
};

// --- 3. Deterministic Stereo Reverb Tank ---

struct ReverbParams final {
    float roomSize{0.65f}; // [0.0, 0.99]
    float damping{0.4f};   // [0.0, 1.0]
    float wetMix{0.25f};   // [0.0, 1.0]
    float width{1.0f};     // [0.0, 1.0]
    bool operator==(const ReverbParams&) const = default;
};

class StereoReverbFx final {
public:
    static std::expected<StereoReverbFx, FxError> create(core::SampleRate sampleRate, ReverbParams params);
    std::expected<void, FxError> setParams(ReverbParams params) noexcept;
    std::expected<void, FxError> processInPlace(StereoBufferView io) noexcept;
    void reset() noexcept;

private:
    struct Comb final {
        std::vector<float> buf;
        std::size_t idx{0};
        float filterStore{0.0f};
    };
    struct Allpass final {
        std::vector<float> buf;
        std::size_t idx{0};
    };

    StereoReverbFx(core::SampleRate sr, ReverbParams params);
    static float processComb(Comb& c, float in, float feedback, float damp) noexcept;
    static float processAllpass(Allpass& a, float in) noexcept;

    ReverbParams params_;
    std::array<Comb, 8> combsL_{};
    std::array<Comb, 8> combsR_{};
    std::array<Allpass, 4> allpassL_{};
    std::array<Allpass, 4> allpassR_{};
};

// --- 4. 2-Band EQ, Saturation, Bitcrush & Decimation ---

struct ToneAndGritParams final {
    float bassGain{1.0f};          // [0.0, 2.0]
    float trebleGain{1.0f};        // [0.0, 2.0]
    float saturationDrive{0.0f};   // [0.0, 1.0]
    std::uint8_t bitDepth{16};     // [1, 16]
    std::uint8_t decimateFactor{1}; // [1, 32]
    bool operator==(const ToneAndGritParams&) const = default;
};

class ToneAndGritFx final {
public:
    static std::expected<ToneAndGritFx, FxError> create(core::SampleRate sampleRate, ToneAndGritParams params);
    std::expected<void, FxError> setParams(ToneAndGritParams params) noexcept;
    std::expected<void, FxError> processInPlace(StereoBufferView io) noexcept;
    void reset() noexcept;
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }

private:
    ToneAndGritFx(core::SampleRate sr, ToneAndGritParams params) noexcept;
    core::SampleRate sampleRate_;
    ToneAndGritParams params_;
    float lowCoeff_{0.05f};
    float highCoeff_{0.35f};
    float lpL_{0.0f}, lpR_{0.0f};
    float hpLpL_{0.0f}, hpLpR_{0.0f};
    std::uint8_t holdCounter_{0};
    float heldL_{0.0f}, heldR_{0.0f};
};

// --- 5. Non-Automatable Live Stutter (CORE-010) ---

class LiveStutterFx final {
public:
    static constexpr bool kAutomatable = false; // Explicitly non-automatable per CORE-010.

    static std::expected<LiveStutterFx, FxError> create(std::size_t maxStutterFrames);
    std::expected<void, FxError> engage(std::size_t loopFrames) noexcept;
    void disengage() noexcept;
    bool engaged() const noexcept { return engaged_; }
    std::expected<void, FxError> processInPlace(StereoBufferView io) noexcept;
    void reset() noexcept;

private:
    explicit LiveStutterFx(std::size_t maxFrames);
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    bool engaged_{false};
    bool capturing_{false};
    std::size_t loopFrames_{0};
    std::size_t pos_{0};
};

// --- 6. Official 4.1.4 Sidechain Ducking & Metronome Click (0 allocations) ---

struct SidechainParams final {
    std::uint32_t attackFrames{220};
    std::uint32_t releaseFrames{8820};
    float shape{0.5f}; // [0.0, 1.0]
    bool operator==(const SidechainParams&) const = default;
};

class SidechainDuckFx final {
public:
    void setParams(SidechainParams p) noexcept;
    void trigger() noexcept;
    [[nodiscard]] float currentDepth() const noexcept { return duckDepth_; }
    [[nodiscard]] float nextGainForSend(float sendAmount) noexcept;
    void advanceSample() noexcept;
    void reset() noexcept;

private:
    SidechainParams params_{};
    bool active_{false};
    bool inAttack_{false};
    std::uint32_t stagePos_{0};
    float duckDepth_{0.0f}; // [0.0 = no duck, 1.0 = full duck]
};

class MetronomeClickFx final {
public:
    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    void trigger(bool accented) noexcept;
    [[nodiscard]] float nextSample(double sampleRate) noexcept;
    void reset() noexcept;

private:
    bool enabled_{false};
    std::uint32_t remainingFrames_{0};
    double phase_{0.0};
    double freqHz_{1000.0};
    float gain_{0.25f};
};

// --- 7. Multi-Track Stereo Master Mixer with Send FX, Sidechain, Metronome & Limiter ---

struct StereoBusInput final {
    std::span<const float> left;
    std::span<const float> right;
    float gain{1.0f};          // [0.0, 2.0]
    float pan{0.0f};           // [-1.0, +1.0]
    float delaySend{0.0f};     // [0.0, 1.0]
    float reverbSend{0.0f};    // [0.0, 1.0]
    float sidechainSend{0.0f}; // [0.0, 1.0] Official 4.1.4 per-track sidechain ducking depth
};

class StereoMasterMixer final {
public:
    static std::expected<StereoMasterMixer, FxError> create(
        core::SampleRate sampleRate,
        std::size_t maxBlockFrames,
        std::size_t maxDelayFrames,
        std::size_t maxStutterFrames);

    StereoDelayFx& delayFx() noexcept { return delay_; }
    StereoReverbFx& reverbFx() noexcept { return reverb_; }
    StereoModFx& modFx() noexcept { return mod_; }
    ToneAndGritFx& toneFx() noexcept { return tone_; }
    LiveStutterFx& stutterFx() noexcept { return stutter_; }
    SidechainDuckFx& sidechainFx() noexcept { return sidechain_; }
    const SidechainDuckFx& sidechainFx() const noexcept { return sidechain_; }
    MetronomeClickFx& metronomeFx() noexcept { return metronome_; }
    const MetronomeClickFx& metronomeFx() const noexcept { return metronome_; }
    void setMasterGain(float gain) noexcept { masterGain_ = std::clamp(gain, 0.0f, 2.5f); }
    float masterGain() const noexcept { return masterGain_; }

    // Steady-state RT mix + sidechain + send FX + master FX + metronome + limiter: 0 heap allocations.
    std::expected<void, FxError> mixAndProcess(
        std::span<const StereoBusInput> buses,
        StereoBufferView masterOut) noexcept;

    void reset() noexcept;

private:
    StereoMasterMixer(core::SampleRate sampleRate,
                      std::size_t maxBlockFrames,
                      StereoDelayFx delay,
                      StereoReverbFx reverb,
                      StereoModFx mod,
                      ToneAndGritFx tone,
                      LiveStutterFx stutter);

    core::SampleRate sampleRate_;
    std::size_t maxBlockFrames_;
    StereoDelayFx delay_;
    StereoReverbFx reverb_;
    StereoModFx mod_;
    ToneAndGritFx tone_;
    LiveStutterFx stutter_;
    SidechainDuckFx sidechain_{};
    MetronomeClickFx metronome_{};
    float masterGain_{1.0f};
    std::vector<float> delaySendL_;
    std::vector<float> delaySendR_;
    std::vector<float> reverbSendL_;
    std::vector<float> reverbSendR_;
    std::vector<float> sidechainCurve_;
};

} // namespace deluge::audio
