// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include "sample_clock.hpp"
#include <array>
#include <cstdint>
#include <expected>

namespace deluge::core {

// Official Deluge 4.1.4 built-in scale presets (Guidebook Ch. 3).
enum class ScalePreset : std::uint8_t {
    Major = 0,
    Minor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    Locrian,
    MelodicMinor,
    HarmonicMinor,
    PentatonicMajor,
    PentatonicMinor,
    Blues,
    WholeTone,
    Chromatic,
    Custom
};

struct ScaleConfig final {
    ScalePreset preset{ScalePreset::Major};
    std::uint8_t rootNote{0};        // 0=C .. 11=B
    std::uint16_t customMask{0x0AB5u}; // 12-bit pitch-class mask (bit 0 = root)
    bool inKeyMode{true};

    bool operator==(const ScaleConfig&) const = default;
};

// Pure scale helpers (0 globals, 0 allocations).
[[nodiscard]] std::uint16_t scaleMaskFor(const ScaleConfig& cfg) noexcept;
[[nodiscard]] std::uint8_t scaleDegreeCount(std::uint16_t mask12) noexcept;
[[nodiscard]] bool isPitchInScale(std::int32_t midiPitch, const ScaleConfig& cfg) noexcept;
[[nodiscard]] std::int32_t quantizePitchToScale(std::int32_t midiPitch, const ScaleConfig& cfg) noexcept;

// Maps a vertical Clip View row index (offset from rootRow) to MIDI pitch [0..127].
// In-Key mode skips out-of-scale notes; Chromatic mode maps 1 row = 1 semitone.
[[nodiscard]] std::int32_t clipRowToMidiPitch(
    std::int32_t rowOffset, std::int32_t baseOctaveRootPitch, const ScaleConfig& cfg) noexcept;

// Official 4.1.4 Isomorphic Keyboard View: pad (x in 0..15, y in 0..7) -> MIDI pitch [0..127].
// Default rowInterval = 5 semitones (perfect fourths), matching Deluge official keyboard layout.
[[nodiscard]] std::int32_t keyboardPadToMidiPitch(
    std::uint8_t padX,
    std::uint8_t padY,
    std::int32_t baseMidiNote,
    std::uint8_t rowInterval,
    const ScaleConfig& cfg) noexcept;

// Official Deluge 4.1.4 Swing specification (Guidebook Ch. 3 / Ch. 14).
// swingAmount in [-49..+49]: 0 = 50% straight, +16 = ~66% triplet swing, negative = early off-beats.
// swingIntervalTicks: duration of one swung subdivision (e.g. 6 ticks = 16th note at 24 PPQN).
struct SwingSpec final {
    std::int8_t amount{0};
    std::uint32_t intervalTicks{6};

    bool operator==(const SwingSpec&) const = default;
};

enum class SwingError { InvalidAmount, InvalidInterval };

[[nodiscard]] std::expected<SwingSpec, SwingError> makeSwingSpec(
    std::int8_t amount, std::uint32_t intervalTicks) noexcept;

// Applies deterministic rational Official 4.1.4 swing offset to a mapped SampleFrame.
// Only odd subdivisions (halfway through each 2*intervalTicks pair) are shifted by
// (amount / 50) * intervalFrames; even beats stay strictly locked to the grid.
[[nodiscard]] SampleFrame applySwingToSampleFrame(
    const SampleClock& clock,
    AbsoluteTick tick,
    SampleFrame unswungFrame,
    const SwingSpec& swing) noexcept;

} // namespace deluge::core
