// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace deluge::adapters::ui {

// Pure, zero-allocation 128x48 monochrome SSD1309 OLED page-major framebuffer
// matching Deluge's physical OLED SPI DMA layout (6 pages x 128 columns = 768 bytes).
class OledFramebuffer final {
public:
    static constexpr std::size_t kWidth = 128;
    static constexpr std::size_t kHeight = 48;
    static constexpr std::size_t kPages = kHeight / 8u;
    static constexpr std::size_t kByteSize = kWidth * kPages; // 768 bytes

    void clear() noexcept { pixels_.fill(0u); }
    void setPixel(std::size_t x, std::size_t y, bool on = true) noexcept;
    bool getPixel(std::size_t x, std::size_t y) const noexcept;
    void drawHorizontalLine(std::size_t y, std::size_t x0 = 0u, std::size_t x1 = kWidth) noexcept;
    void invertRowBand(std::size_t yStart, std::size_t height) noexcept;

    // Draws crisp 5x7 uppercase/ASCII text (6px advance per character, clips safely).
    void drawText(std::size_t x, std::size_t y, std::string_view text) noexcept;

    std::span<const std::uint8_t, kByteSize> bytes() const noexcept { return pixels_; }
    const std::uint8_t* data() const noexcept { return pixels_.data(); }

private:
    std::array<std::uint8_t, kByteSize> pixels_{};
};

struct OledStatusSnapshot final {
    std::string_view songName{"NEW SONG"};
    std::uint16_t bpm{120};
    std::uint8_t trackCount{0};
    std::uint8_t activeSection{0};
    bool playing{false};
    bool stutterActive{false};
    bool sdMounted{false};
    std::uint32_t maxIsrUs{0};
    std::uint32_t xrunCount{0};
    std::string_view popupNotice{};
};

// Renders the live Session/Transport status screen (header + transport + ISR telemetry + SD sandbox badge).
void renderOledStatusScreen(OledFramebuffer& fb, const OledStatusSnapshot& snap) noexcept;

// Renders the read-only /SONGS browser screen with highlighted selection bar.
void renderOledSongBrowser(
    OledFramebuffer& fb,
    std::span<const std::string_view> songNames,
    std::size_t selectedIndex) noexcept;

} // namespace deluge::adapters::ui
