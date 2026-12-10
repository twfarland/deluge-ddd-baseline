// SPDX-License-Identifier: GPL-3.0-or-later
#include "musical_feel.hpp"
#include <algorithm>

namespace deluge::core {
namespace {

constexpr std::uint16_t kPresetMasks[] = {
    0b101010110101u, // Major (0,2,4,5,7,9,11)
    0b010110101101u, // Minor (0,2,3,5,7,8,10)
    0b011010101101u, // Dorian (0,2,3,5,7,9,10)
    0b010110101011u, // Phrygian (0,1,3,5,7,8,10)
    0b101011010101u, // Lydian (0,2,4,6,7,9,11)
    0b011010110101u, // Mixolydian (0,2,4,5,7,9,10)
    0b010101101011u, // Locrian (0,1,3,5,6,8,10)
    0b101010101101u, // MelodicMinor (0,2,3,5,7,9,11)
    0b100110101101u, // HarmonicMinor (0,2,3,5,7,8,11)
    0b001010010101u, // PentatonicMajor (0,2,4,7,9)
    0b010010101001u, // PentatonicMinor (0,3,5,7,10)
    0b010011101001u, // Blues (0,3,5,6,7,10)
    0b010101010101u, // WholeTone (0,2,4,6,8,10)
    0b111111111111u, // Chromatic
};

std::int32_t floorDiv(std::int32_t a, std::int32_t b) noexcept {
    const std::int32_t q = a / b;
    const std::int32_t r = a % b;
    return (r < 0) ? (q - 1) : q;
}

std::int32_t floorMod(std::int32_t a, std::int32_t b) noexcept {
    const std::int32_t r = a % b;
    return (r < 0) ? (r + b) : r;
}

} // namespace

std::uint16_t scaleMaskFor(const ScaleConfig& cfg) noexcept {
    if (cfg.preset == ScalePreset::Custom) {
        const std::uint16_t masked = static_cast<std::uint16_t>((cfg.customMask & 0x0FFFu) | 0x0001u);
        return masked;
    }
    const auto idx = static_cast<std::size_t>(cfg.preset);
    if (idx >= std::size(kPresetMasks)) return 0x0FFFu;
    return kPresetMasks[idx];
}

std::uint8_t scaleDegreeCount(std::uint16_t mask12) noexcept {
    std::uint8_t count = 0u;
    for (unsigned bit = 0; bit < 12u; ++bit) {
        if (((static_cast<unsigned>(mask12) >> bit) & 1u) != 0u) ++count;
    }
    return count == 0u ? 1u : count;
}

bool isPitchInScale(std::int32_t midiPitch, const ScaleConfig& cfg) noexcept {
    const std::uint16_t mask = scaleMaskFor(cfg);
    const std::int32_t rel = floorMod(midiPitch - static_cast<std::int32_t>(cfg.rootNote % 12u), 12);
    return ((static_cast<unsigned>(mask) >> static_cast<unsigned>(rel)) & 1u) != 0u;
}

std::int32_t quantizePitchToScale(std::int32_t midiPitch, const ScaleConfig& cfg) noexcept {
    const std::int32_t clamped = std::clamp<std::int32_t>(midiPitch, 0, 127);
    if (isPitchInScale(clamped, cfg)) return clamped;
    for (std::int32_t delta = 1; delta <= 11; ++delta) {
        if (clamped - delta >= 0 && isPitchInScale(clamped - delta, cfg)) return clamped - delta;
        if (clamped + delta <= 127 && isPitchInScale(clamped + delta, cfg)) return clamped + delta;
    }
    return clamped;
}

std::int32_t clipRowToMidiPitch(
    std::int32_t rowOffset, std::int32_t baseOctaveRootPitch, const ScaleConfig& cfg) noexcept {
    const std::int32_t root = baseOctaveRootPitch + static_cast<std::int32_t>(cfg.rootNote % 12u);
    if (!cfg.inKeyMode) {
        return std::clamp<std::int32_t>(root + rowOffset, 0, 127);
    }
    const std::uint16_t mask = scaleMaskFor(cfg);
    std::array<std::int32_t, 12> degrees{};
    std::int32_t degCount = 0;
    for (std::int32_t s = 0; s < 12; ++s) {
        if (((static_cast<unsigned>(mask) >> static_cast<unsigned>(s)) & 1u) != 0u) {
            degrees[static_cast<std::size_t>(degCount++)] = s;
        }
    }
    const std::int32_t octaves = floorDiv(rowOffset, degCount);
    const std::int32_t degree = floorMod(rowOffset, degCount);
    return std::clamp<std::int32_t>(root + octaves * 12 + degrees[static_cast<std::size_t>(degree)], 0, 127);
}

std::int32_t keyboardPadToMidiPitch(
    std::uint8_t padX,
    std::uint8_t padY,
    std::int32_t baseMidiNote,
    std::uint8_t rowInterval,
    const ScaleConfig& cfg) noexcept {
    const std::int32_t step = static_cast<std::int32_t>(padX) + static_cast<std::int32_t>(padY) * static_cast<std::int32_t>(rowInterval);
    if (!cfg.inKeyMode) {
        return std::clamp<std::int32_t>(baseMidiNote + step, 0, 127);
    }
    return clipRowToMidiPitch(step, baseMidiNote - static_cast<std::int32_t>(cfg.rootNote % 12u), cfg);
}

std::expected<SwingSpec, SwingError> makeSwingSpec(std::int8_t amount, std::uint32_t intervalTicks) noexcept {
    if (amount < -49 || amount > 49) return std::unexpected(SwingError::InvalidAmount);
    if (intervalTicks == 0u || intervalTicks > 960u) return std::unexpected(SwingError::InvalidInterval);
    return SwingSpec{amount, intervalTicks};
}

SampleFrame applySwingToSampleFrame(
    const SampleClock& clock,
    AbsoluteTick tick,
    SampleFrame unswungFrame,
    const SwingSpec& swing) noexcept {
    if (swing.amount == 0 || swing.intervalTicks == 0u) return unswungFrame;
    const std::uint64_t pairTicks = static_cast<std::uint64_t>(swing.intervalTicks) * 2ULL;
    const std::uint64_t posInPair = tick.value() % pairTicks;
    if (posInPair != static_cast<std::uint64_t>(swing.intervalTicks)) return unswungFrame;

    // Interval duration in frames = intervalTicks * 60 * sampleRate / (bpm * tpqn)
    const std::uint64_t num =
        static_cast<std::uint64_t>(swing.intervalTicks) * 60ULL * static_cast<std::uint64_t>(clock.rate.value());
    const std::uint64_t den =
        static_cast<std::uint64_t>(clock.bpm.value()) * static_cast<std::uint64_t>(clock.ticksPerQuarter.value());
    if (den == 0u) return unswungFrame;
    const std::uint64_t intervalFrames = num / den;
    const std::uint64_t absAmount = static_cast<std::uint64_t>(swing.amount < 0 ? -swing.amount : swing.amount);
    const std::uint64_t shiftFrames = (intervalFrames * absAmount) / 50ULL;

    const std::uint64_t base = unswungFrame.value();
    const std::uint64_t adjusted = (swing.amount > 0)
        ? (base + shiftFrames)
        : ((base > shiftFrames) ? (base - shiftFrames) : 0ULL);
    return *SampleFrame::create(adjusted);
}

} // namespace deluge::core
