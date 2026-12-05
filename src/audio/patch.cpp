// SPDX-License-Identifier: GPL-3.0-or-later
#include "patch.hpp"

#include <cmath>

namespace deluge::audio {

namespace {

bool isFiniteInRange(float value, float lo, float hi) noexcept {
    return std::isfinite(value) && value >= lo && value <= hi;
}

} // namespace

std::expected<PatchDefinition, PatchError> PatchDefinition::create(
    Waveform waveform,
    EnvelopeSpec envelope,
    FilterSpec filter,
    float masterGain) {
    switch (waveform) {
    case Waveform::Sine:
    case Waveform::Saw:
    case Waveform::Square:
    case Waveform::Triangle:
        break;
    default:
        return std::unexpected(PatchError::UnsupportedWaveform);
    }
    switch (filter.kind) {
    case FilterKind::Off:
    case FilterKind::LowPassSvf:
    case FilterKind::BandPassSvf:
        break;
    default:
        return std::unexpected(PatchError::InvalidCutoff);
    }
    if (!isFiniteInRange(envelope.sustainLevel, 0.0f, 1.0f)) {
        return std::unexpected(PatchError::InvalidSustainLevel);
    }
    if (!isFiniteInRange(filter.cutoffNormalized, 0.0f, 1.0f)) {
        return std::unexpected(PatchError::InvalidCutoff);
    }
    if (!isFiniteInRange(filter.resonanceNormalized, 0.0f, 0.95f)) {
        return std::unexpected(PatchError::InvalidResonance);
    }
    if (!isFiniteInRange(masterGain, 0.0f, 1.0f)) {
        return std::unexpected(PatchError::InvalidMasterGain);
    }
    return PatchDefinition(waveform, envelope, filter, masterGain);
}

std::expected<PatchDefinition, PatchError> applyPatchOverride(
    const PatchDefinition& base,
    const PatchOverride& overrideLayer) {
    auto env = base.envelope();
    if (overrideLayer.attackFrames.has_value()) {
        env.attackFrames = *overrideLayer.attackFrames;
    }
    if (overrideLayer.decayFrames.has_value()) {
        env.decayFrames = *overrideLayer.decayFrames;
    }
    if (overrideLayer.sustainLevel.has_value()) {
        env.sustainLevel = *overrideLayer.sustainLevel;
    }
    if (overrideLayer.releaseFrames.has_value()) {
        env.releaseFrames = *overrideLayer.releaseFrames;
    }

    auto flt = base.filter();
    if (overrideLayer.filterKind.has_value()) {
        flt.kind = *overrideLayer.filterKind;
    }
    if (overrideLayer.cutoffNormalized.has_value()) {
        flt.cutoffNormalized = *overrideLayer.cutoffNormalized;
    }
    if (overrideLayer.resonanceNormalized.has_value()) {
        flt.resonanceNormalized = *overrideLayer.resonanceNormalized;
    }

    const Waveform wf = overrideLayer.waveform.value_or(base.waveform());
    const float gain = overrideLayer.masterGain.value_or(base.masterGain());
    return PatchDefinition::create(wf, env, flt, gain);
}

} // namespace deluge::audio
