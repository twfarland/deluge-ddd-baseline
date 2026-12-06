// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace deluge::adapters::ui {

struct PadRgb final {
    std::uint8_t r{0};
    std::uint8_t g{0};
    std::uint8_t b{0};
    bool operator==(const PadRgb&) const = default;
};

struct PicPadCoord final {
    std::uint8_t x{0}; // 0..15 main grid, 16 mute sidebar, 17 section launch sidebar
    std::uint8_t y{0}; // 0..7 bottom-to-top row
    bool operator==(const PicPadCoord&) const = default;
};

// Pure, zero-allocation 18x8 RGB pad grid matching Deluge 144-pad + 16-sidebar hardware.
class PadGridRgbFrame final {
public:
    static constexpr std::size_t kMainCols = 16;
    static constexpr std::size_t kTotalCols = 18;
    static constexpr std::size_t kRows = 8;
    static constexpr std::size_t kColumnPairs = 9;
    static constexpr std::size_t kPicPairPacketBytes = 49; // 1 cmd byte + 16 * 3 RGB bytes

    void clear() noexcept { pixels_.fill(PadRgb{}); }
    void set(std::size_t x, std::size_t y, PadRgb color) noexcept;
    PadRgb get(std::size_t x, std::size_t y) const noexcept;

    // Encodes column pair `pairIdx` (0..8) into the exact 49-byte Deluge PIC UART packet
    // (command 1 + pairIdx, then y=0..7 for col 2*pairIdx, then y=0..7 for col 2*pairIdx+1).
    void encodePicColumnPairPacket(
        std::size_t pairIdx,
        std::span<std::uint8_t, kPicPairPacketBytes> out,
        std::uint8_t maxBrightness = 64u) const noexcept;

private:
    std::array<PadRgb, kTotalCols * kRows> pixels_{};
};

struct PadGridSessionSnapshot final {
    std::uint8_t trackCount{0};
    std::uint8_t selectedTrack{0};
    std::uint8_t activeSection{0};
    std::uint8_t playheadCol{0}; // 0..15
    bool playing{false};
    bool browserOpen{false};
    std::array<bool, PadGridRgbFrame::kRows> trackMuted{};
    std::array<bool, PadGridRgbFrame::kRows> trackIsKit{};
    std::array<std::uint16_t, PadGridRgbFrame::kRows> activeStepMask{}; // bit x = step lit
};

// Renders the live Session 18x8 RGB pad grid (zero dynamic heap allocations).
void renderPadGridSession(PadGridRgbFrame& frame, const PadGridSessionSnapshot& snap) noexcept;

// Decodes a Deluge PIC UART byte (< 144) into physical pad coordinates (x in 0..17, y in 0..7).
std::optional<PicPadCoord> decodePicPadByte(std::uint8_t rawByte) noexcept;

// Pure, zero-allocation 2-bit quadrature rotary encoder decoder (Detented or Continuous).
class QuadratureEncoderState final {
public:
    void initialize(bool pinA, bool pinB) noexcept;
    std::int8_t observe(bool pinA, bool pinB, bool invert) noexcept;
    std::int8_t consumeDetents(std::int8_t edgesPerDetent = 4) noexcept;
    std::int8_t consumeRawSteps() noexcept;

private:
    std::uint8_t lastState_{0};
    std::int16_t pendingEdges_{0};
};

} // namespace deluge::adapters::ui
