// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "official_dsp_kernels.hpp"
#include "subtractive_engine.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::audio::official {

enum class OfficialSynthMode : std::uint8_t { Subtractive = 0, Fm = 1, RingMod = 2 };
enum class OfficialPolyMode : std::uint8_t { Poly = 0, Mono = 1, Legato = 2 };

struct OfficialVoiceConfig final {
    OfficialSynthMode synthMode{OfficialSynthMode::Subtractive};
    OfficialPolyMode polyMode{OfficialPolyMode::Poly};
    OfficialLpfMode lpfMode{OfficialLpfMode::Transistor24dB};
    bool hpfEnabled{false};
    Waveform osc1Wave{Waveform::Saw};
    Waveform osc2Wave{Waveform::Square};
    bool osc1Analog{false};
    bool osc2Analog{false};
    bool osc2Sync{false};
    Waveform lfo1Wave{Waveform::Sine};
    Waveform lfo2Wave{Waveform::Triangle};
    std::int8_t soundTranspose{0};
    std::int8_t osc1Transpose{0};
    std::int8_t osc1Cents{0};
    std::int8_t osc2Transpose{0};
    std::int8_t osc2Cents{0};
    std::int8_t mod1Transpose{0};
    std::int8_t mod1Cents{0};
    std::int8_t mod2Transpose{0};
    std::int8_t mod2Cents{0};
    bool mod2ToMod1{false};
    std::uint8_t unisonNum{1};
    std::int8_t unisonDetune{8};
    std::uint8_t unisonStereoSpread{0};
    std::uint8_t clippingAmount{0};
    std::uint8_t lfo1SyncLevel{0};
    std::uint8_t lfo2SyncLevel{0};
    std::uint16_t bpm{120u};
    float portamentoSeconds{0.0f};
    OfficialPatchState patch{};
};

// Pure, zero-global, zero-RT-alloc Official 4.1.4 Q31 core DSP voice engine.
// Supports Subtractive, RingMod, and 2-Carrier/2-Modulator FM with exact Official
// Patcher, curved Envelopes, Transistor Ladder LPF/HPF, Unison, and Legato.
class OfficialVoiceEngine final {
public:
    static std::expected<OfficialVoiceEngine, EngineError> create(
        core::SampleRate sampleRate,
        const OfficialVoiceConfig& config,
        std::size_t maxVoices,
        core::SampleFrame origin);

    std::expected<RenderBlockResult, EngineError> renderStereoBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        StereoBufferView stereoOut);

    void reset(core::SampleFrame origin) noexcept;
    void setLiveParamRaw(OfficialParamId param, q31_t rawValue) noexcept;
    void setLiveFilter01(float lpfCut01, float lpfRes01, float hpfCut01, float hpfRes01) noexcept;
    void setLiveSynthParams(std::uint8_t unisonNum, float ringModMix, float portamentoSeconds) noexcept;
    void setVoiceAllocationPolicy(VoiceAllocationPolicy p) noexcept { allocPolicy_ = p; }
    core::SampleRate sampleRate() const noexcept { return sampleRate_; }
    core::SampleFrame cursor() const noexcept { return cursor_; }
    std::size_t activeVoiceCount() const noexcept;

private:
    static constexpr std::size_t kMaxUnison = 8;

    struct UnisonPart final {
        std::uint32_t osc1Phase{0};
        std::uint32_t osc2Phase{0};
        std::uint32_t mod1Phase{0};
        std::uint32_t mod2Phase{0};
        q31_t carrier1Fb{0};
        q31_t carrier2Fb{0};
        q31_t mod1Fb{0};
        q31_t mod2Fb{0};
    };

    struct VoiceSlot final {
        bool active{false};
        core::EventIdentity identity{
            *core::ActivationId::create(1),
            *core::NoteId::create(1),
            *core::AbsoluteTick::create(0)};
        core::Pitch pitch{*core::Pitch::create(60)};
        std::uint8_t velocity{64};
        double glideSemi{60.0};
        std::uint64_t lastOffFrame{0xFFFFFFFFFFFFFFFFULL};
        OfficialEnvStage preOffStage1{OfficialEnvStage::Off};
        OfficialEnvStage preOffStage2{OfficialEnvStage::Off};
        std::uint32_t preOffPos1{0};
        std::uint32_t preOffPos2{0};
        std::uint32_t lfo2Phase{0};
        OfficialEnvelope env1{};
        OfficialEnvelope env2{};
        OfficialLpLadder lpf{};
        OfficialHpLadder hpf{};
        std::array<UnisonPart, kMaxUnison> parts{};
    };

    OfficialVoiceEngine(core::SampleRate sr, const OfficialVoiceConfig& cfg,
                        std::size_t maxVoices, core::SampleFrame origin);

    struct UnisonIncs final {
        std::array<std::uint32_t, kMaxUnison> osc1{};
        std::array<std::uint32_t, kMaxUnison> osc2{};
        std::array<std::uint32_t, kMaxUnison> mod1{};
        std::array<std::uint32_t, kMaxUnison> mod2{};
    };

    std::expected<void, EngineError> applyEvent(const core::SampleEvent& ev) noexcept;
    bool evaluateVoiceBlockParams(
        VoiceSlot& v, std::size_t count, q31_t lfo1Val,
        std::array<q31_t, kOfficialParamCount>& fv) noexcept;
    UnisonIncs computeUnisonIncrements(
        double glideSemi, const std::array<q31_t, kOfficialParamCount>& fv) const noexcept;
    void renderVoiceSubBlock(
        VoiceSlot& v, std::size_t offset, std::size_t count,
        q31_t lfo1Val, StereoBufferView stereoOut) noexcept;
    q31_t renderFmUnisonSample(
        UnisonPart& u, const std::array<q31_t, kOfficialParamCount>& fv,
        std::uint32_t inc1, std::uint32_t inc2, std::uint32_t m1Inc, std::uint32_t m2Inc) noexcept;
    q31_t renderSubUnisonSample(
        UnisonPart& u, const std::array<q31_t, kOfficialParamCount>& fv,
        std::uint32_t inc1, std::uint32_t inc2) noexcept;

    core::SampleRate sampleRate_;
    OfficialVoiceConfig cfg_;
    core::SampleFrame cursor_;
    VoiceAllocationPolicy allocPolicy_{VoiceAllocationPolicy::StealOldest};
    std::uint32_t lfo1Phase_{0};
    std::uint32_t rngState_{0x12345678u};
    bool hasLastSemi_{false};
    bool lpfFreqHasCable_{false};
    double lastSemi_{60.0};
    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> backupVoices_;
};

} // namespace deluge::audio::official
