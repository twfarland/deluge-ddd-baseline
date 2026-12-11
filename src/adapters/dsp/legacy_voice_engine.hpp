// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "official_xml_importer.hpp"
#include "patch.hpp"
#include "voice_engine.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::adapters::dsp {

// Translates an imported official 4.x patch summary into a validated audio::PatchDefinition.
std::expected<audio::PatchDefinition, audio::PatchError> translateImportedPatch(
    const persistence::ImportedPatchSummary& summary);

// Explicit fixed-capacity legacy Q31 fixed-point voice engine adapter.
// Bridges src/deluge/util/fixedpoint.h Q31 arithmetic, legacy-style 32-bit phase
// accumulator oscillators, Q31 ADSR envelope, and 2x-oversampled Q31 SVF behind
// deluge::audio::VoiceEngine without exposing legacy globals or hardware headers.
//
// Non-RT setup (`create`) pre-allocates voice and staging buffers once.
// Steady-state `renderBlock` and `renderBlockQ31` perform 0 dynamic heap allocations
// and preserve complete engine state atomically on any error.
class LegacyFixedPointVoiceEngine final : public audio::VoiceEngine {
public:
    static std::expected<LegacyFixedPointVoiceEngine, audio::EngineError> create(
        core::SampleRate rate,
        audio::PatchDefinition patch,
        core::SampleFrame origin,
        std::size_t maxVoices);

    std::expected<audio::RenderBlockResult, audio::EngineError> renderBlock(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        std::span<float> monoOut) override;

    // Direct Q31 fixed-point rendering into caller-owned int32_t buffer (0 allocations).
    std::expected<audio::RenderBlockResult, audio::EngineError> renderBlockQ31(
        core::SampleFrame begin,
        core::SampleFrame end,
        std::span<const core::SampleEvent> events,
        std::span<std::int32_t> q31Out);

    void reset(core::SampleFrame origin) noexcept override;

    core::SampleRate sampleRate() const noexcept override { return rate_; }
    core::SampleFrame cursor() const noexcept override { return cursor_; }
    std::size_t activeVoiceCount() const noexcept override;
    std::size_t maxVoices() const noexcept override { return maxVoices_; }
    const audio::PatchDefinition& patch() const noexcept { return patch_; }

private:
    enum class EnvStage : std::uint8_t { Idle = 0, Attack = 1, Decay = 2, Sustain = 3, Release = 4 };

    struct VoiceSlot final {
        bool active{false};
        core::EventIdentity identity{
            core::ActivationId::create(1).value(),
            core::NoteId::create(1).value(),
            core::AbsoluteTick::create(0).value()};
        std::int32_t pitch{60};
        std::int32_t velocityQ31{0};
        std::uint32_t phase{0};
        std::uint32_t phaseIncrement{0};
        EnvStage stage{EnvStage::Idle};
        std::int32_t envQ31{0};
        std::int32_t releaseStartQ31{0};
        std::uint32_t stageFrame{0};
        std::int32_t svfLow{0};
        std::int32_t svfBand{0};
    };

    LegacyFixedPointVoiceEngine(
        core::SampleRate rate,
        audio::PatchDefinition patch,
        core::SampleFrame origin,
        std::size_t maxVoices);

    static bool sameIdentity(const VoiceSlot& slot, const core::SampleEvent& ev) noexcept;
    std::expected<void, audio::EngineError> applyEvent(
        std::vector<VoiceSlot>& slots, const core::SampleEvent& ev) const noexcept;
    bool advanceVoiceEnvelope(VoiceSlot& slot) const noexcept;
    std::int32_t renderSingleFrame(std::vector<VoiceSlot>& slots) const noexcept;

    core::SampleRate rate_;
    audio::PatchDefinition patch_;
    core::SampleFrame cursor_;
    std::size_t maxVoices_;
    std::int32_t masterGainQ31_;
    std::int32_t sustainQ31_;
    std::int32_t svfFcQ31_;
    std::int32_t svfQQ31_;
    std::int32_t svfInQ31_;

    std::vector<VoiceSlot> voices_;
    std::vector<VoiceSlot> stagedVoices_;
};

} // namespace deluge::adapters::dsp
