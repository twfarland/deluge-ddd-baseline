// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

namespace deluge::audio {

enum class PatchError {
    InvalidSustainLevel,
    InvalidCutoff,
    InvalidResonance,
    InvalidMasterGain,
    UnsupportedWaveform
};

enum class Waveform : std::uint8_t {
    Sine = 0,
    Saw = 1,
    Square = 2,
    Triangle = 3
};

enum class FilterKind : std::uint8_t {
    Off = 0,
    LowPassSvf = 1,
    BandPassSvf = 2
};

struct EnvelopeSpec final {
    std::uint32_t attackFrames{16};
    std::uint32_t decayFrames{32};
    float sustainLevel{0.7f};
    std::uint32_t releaseFrames{24};
    bool operator==(const EnvelopeSpec&) const = default;
};

struct FilterSpec final {
    FilterKind kind{FilterKind::Off};
    float cutoffNormalized{0.75f};
    float resonanceNormalized{0.1f};
    bool operator==(const FilterSpec&) const = default;
};

// Explicit authored patch definition (separate from running voice state).
class PatchDefinition final {
public:
    static std::expected<PatchDefinition, PatchError> create(
        Waveform waveform,
        EnvelopeSpec envelope,
        FilterSpec filter,
        float masterGain);

    Waveform waveform() const noexcept { return waveform_; }
    const EnvelopeSpec& envelope() const noexcept { return envelope_; }
    const FilterSpec& filter() const noexcept { return filter_; }
    float masterGain() const noexcept { return masterGain_; }

    bool operator==(const PatchDefinition&) const = default;

private:
    PatchDefinition(Waveform waveform, EnvelopeSpec envelope, FilterSpec filter, float masterGain) noexcept
        : waveform_(waveform), envelope_(envelope), filter_(filter), masterGain_(masterGain) {}

    Waveform waveform_;
    EnvelopeSpec envelope_;
    FilterSpec filter_;
    float masterGain_;
};

// ADR A023: Clip-level patch parameter override layer (does not mutate Track base patch).
struct PatchOverride final {
    std::optional<Waveform> waveform;
    std::optional<std::uint32_t> attackFrames;
    std::optional<std::uint32_t> decayFrames;
    std::optional<float> sustainLevel;
    std::optional<std::uint32_t> releaseFrames;
    std::optional<FilterKind> filterKind;
    std::optional<float> cutoffNormalized;
    std::optional<float> resonanceNormalized;
    std::optional<float> masterGain;

    bool operator==(const PatchOverride&) const = default;
};

std::expected<PatchDefinition, PatchError> applyPatchOverride(
    const PatchDefinition& base,
    const PatchOverride& overrideLayer);

} // namespace deluge::audio
