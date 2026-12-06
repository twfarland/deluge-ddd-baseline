// SPDX-License-Identifier: GPL-3.0-or-later
#include "pad_grid_renderer.hpp"
#include <algorithm>

namespace deluge::adapters::ui {
namespace {

constexpr std::uint8_t kPicSetColourTwoColsCmd = 1u;

constexpr std::array<PadRgb, PadGridRgbFrame::kRows> kTrackPalette{{
    {0, 180, 255},   // Track 0: cyan
    {255, 80, 180},  // Track 1: magenta
    {255, 180, 0},   // Track 2: amber
    {80, 255, 110},  // Track 3: green
    {150, 100, 255}, // Track 4: violet
    {255, 90, 60},   // Track 5: coral
    {70, 220, 200},  // Track 6: teal
    {220, 220, 90},  // Track 7: yellow
}};

PadRgb scaleColor(PadRgb c, std::uint8_t num, std::uint8_t den) noexcept {
    return PadRgb{
        static_cast<std::uint8_t>((static_cast<std::uint16_t>(c.r) * num) / den),
        static_cast<std::uint8_t>((static_cast<std::uint16_t>(c.g) * num) / den),
        static_cast<std::uint8_t>((static_cast<std::uint16_t>(c.b) * num) / den)};
}

// Standard Gray-code 2-bit quadrature state transition table indexed by (prev << 2) | curr.
constexpr std::array<std::int8_t, 16> kQuadTable{{
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
}};

} // namespace

void PadGridRgbFrame::set(std::size_t x, std::size_t y, PadRgb color) noexcept {
    if (x >= kTotalCols || y >= kRows) return;
    pixels_[y * kTotalCols + x] = color;
}

PadRgb PadGridRgbFrame::get(std::size_t x, std::size_t y) const noexcept {
    if (x >= kTotalCols || y >= kRows) return PadRgb{};
    return pixels_[y * kTotalCols + x];
}

void PadGridRgbFrame::encodePicColumnPairPacket(
    std::size_t pairIdx,
    std::span<std::uint8_t, kPicPairPacketBytes> out,
    std::uint8_t maxBrightness) const noexcept {
    const std::size_t clampedPair = std::min(pairIdx, kColumnPairs - 1u);
    const std::size_t colLeft = clampedPair * 2u;
    const std::size_t colRight = colLeft + 1u;

    out[0] = static_cast<std::uint8_t>(kPicSetColourTwoColsCmd + clampedPair);
    std::size_t pos = 1u;
    auto writeCol = [&](std::size_t col) noexcept {
        for (std::size_t y = 0; y < kRows; ++y) {
            const PadRgb c = scaleColor(get(col, y), maxBrightness, 255u);
            out[pos++] = c.r;
            out[pos++] = c.g;
            out[pos++] = c.b;
        }
    };
    writeCol(colLeft);
    writeCol(colRight);
}

void renderPadGridSession(PadGridRgbFrame& frame, const PadGridSessionSnapshot& snap) noexcept {
    frame.clear();
    const std::size_t rows = std::min<std::size_t>(snap.trackCount, PadGridRgbFrame::kRows);

    for (std::size_t y = 0; y < rows; ++y) {
        const PadRgb base = kTrackPalette[y];
        const bool isSelected = (y == snap.selectedTrack);
        const bool muted = snap.trackMuted[y];

        for (std::size_t x = 0; x < PadGridRgbFrame::kMainCols; ++x) {
            const bool stepOn = ((static_cast<std::uint32_t>(snap.activeStepMask[y]) >> x) & 1u) != 0u;
            PadRgb col = stepOn ? base : scaleColor(base, isSelected ? 48u : 18u, 255u);
            if (muted) col = scaleColor(col, 40u, 255u);
            if (snap.playing && x == (snap.playheadCol & 0x0Fu)) {
                col = PadRgb{255u, 255u, 255u};
            }
            frame.set(x, y, col);
        }

        // Sidebar col 16: mute/unmute status (Official green = active, amber = muted)
        frame.set(16u, y, muted ? PadRgb{220u, 110u, 0u} : PadRgb{0u, 220u, 60u});
    }

    // Sidebar col 17: section launch pads (rows 0..3)
    for (std::size_t s = 0; s < 4u; ++s) {
        const bool active = (s == snap.activeSection);
        frame.set(17u, s, active ? PadRgb{160u, 80u, 255u} : PadRgb{28u, 20u, 64u});
    }
    if (snap.browserOpen) {
        for (std::size_t y = 0; y < PadGridRgbFrame::kRows; ++y) {
            frame.set(17u, y, PadRgb{0u, 120u, 255u});
        }
    }
}

std::optional<PicPadCoord> decodePicPadByte(std::uint8_t rawByte) noexcept {
    if (rawByte >= 144u) return std::nullopt;
    std::uint8_t y = static_cast<std::uint8_t>(rawByte / 9u);
    std::uint8_t x = static_cast<std::uint8_t>((rawByte - y * 9u) << 1u);
    if (y >= PadGridRgbFrame::kRows) {
        y = static_cast<std::uint8_t>(y - PadGridRgbFrame::kRows);
        x = static_cast<std::uint8_t>(x + 1u);
    }
    if (x >= PadGridRgbFrame::kTotalCols || y >= PadGridRgbFrame::kRows) {
        return std::nullopt;
    }
    return PicPadCoord{x, y};
}

void QuadratureEncoderState::initialize(bool pinA, bool pinB) noexcept {
    lastState_ = static_cast<std::uint8_t>((pinA ? 2u : 0u) | (pinB ? 1u : 0u));
    pendingEdges_ = 0;
}

std::int8_t QuadratureEncoderState::observe(bool pinA, bool pinB, bool invert) noexcept {
    const std::uint8_t curr = static_cast<std::uint8_t>((pinA ? 2u : 0u) | (pinB ? 1u : 0u));
    const std::size_t idx = (static_cast<std::size_t>(lastState_) << 2u) | static_cast<std::size_t>(curr);
    std::int8_t delta = kQuadTable[idx];
    lastState_ = curr;
    if (invert) delta = static_cast<std::int8_t>(-delta);
    pendingEdges_ = static_cast<std::int16_t>(std::clamp<int>(pendingEdges_ + delta, -120, 120));
    return delta;
}

std::int8_t QuadratureEncoderState::consumeDetents(std::int8_t edgesPerDetent) noexcept {
    if (edgesPerDetent <= 0) return 0;
    const std::int8_t detents = static_cast<std::int8_t>(pendingEdges_ / edgesPerDetent);
    pendingEdges_ = static_cast<std::int16_t>(pendingEdges_ - detents * edgesPerDetent);
    return detents;
}

std::int8_t QuadratureEncoderState::consumeRawSteps() noexcept {
    const std::int8_t steps = static_cast<std::int8_t>(std::clamp<int>(pendingEdges_, -127, 127));
    pendingEdges_ = 0;
    return steps;
}

} // namespace deluge::adapters::ui
