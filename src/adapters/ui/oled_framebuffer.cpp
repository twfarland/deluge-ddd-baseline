// SPDX-License-Identifier: GPL-3.0-or-later
#include "oled_framebuffer.hpp"
#include <algorithm>
#include <cctype>

namespace deluge::adapters::ui {
namespace {

// Compact 5x7 column-major bitmap glyph table for ASCII 0x20 (' ') .. 0x5F ('_').
// Lowercase ASCII letters fold cleanly to uppercase for crisp 128x48 readability.
constexpr std::array<std::uint8_t, 5> glyphFor(char raw) noexcept {
    const unsigned char c = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(raw)));
    switch (c) {
        case '0': return {0x3E, 0x51, 0x49, 0x45, 0x3E};
        case '1': return {0x00, 0x42, 0x7F, 0x40, 0x00};
        case '2': return {0x42, 0x61, 0x51, 0x49, 0x46};
        case '3': return {0x21, 0x41, 0x45, 0x4B, 0x31};
        case '4': return {0x18, 0x14, 0x12, 0x7F, 0x10};
        case '5': return {0x27, 0x45, 0x45, 0x45, 0x39};
        case '6': return {0x3C, 0x4A, 0x49, 0x49, 0x30};
        case '7': return {0x01, 0x71, 0x09, 0x05, 0x03};
        case '8': return {0x36, 0x49, 0x49, 0x49, 0x36};
        case '9': return {0x06, 0x49, 0x49, 0x29, 0x1E};
        case 'A': return {0x7E, 0x11, 0x11, 0x11, 0x7E};
        case 'B': return {0x7F, 0x49, 0x49, 0x49, 0x36};
        case 'C': return {0x3E, 0x41, 0x41, 0x41, 0x22};
        case 'D': return {0x7F, 0x41, 0x41, 0x22, 0x1C};
        case 'E': return {0x7F, 0x49, 0x49, 0x49, 0x41};
        case 'F': return {0x7F, 0x09, 0x09, 0x09, 0x01};
        case 'G': return {0x3E, 0x41, 0x49, 0x49, 0x7A};
        case 'H': return {0x7F, 0x08, 0x08, 0x08, 0x7F};
        case 'I': return {0x00, 0x41, 0x7F, 0x41, 0x00};
        case 'J': return {0x20, 0x40, 0x41, 0x3F, 0x01};
        case 'K': return {0x7F, 0x08, 0x14, 0x22, 0x41};
        case 'L': return {0x7F, 0x40, 0x40, 0x40, 0x40};
        case 'M': return {0x7F, 0x02, 0x0C, 0x02, 0x7F};
        case 'N': return {0x7F, 0x04, 0x08, 0x10, 0x7F};
        case 'O': return {0x3E, 0x41, 0x41, 0x41, 0x3E};
        case 'P': return {0x7F, 0x09, 0x09, 0x09, 0x06};
        case 'Q': return {0x3E, 0x41, 0x51, 0x21, 0x5E};
        case 'R': return {0x7F, 0x09, 0x19, 0x29, 0x46};
        case 'S': return {0x46, 0x49, 0x49, 0x49, 0x31};
        case 'T': return {0x01, 0x01, 0x7F, 0x01, 0x01};
        case 'U': return {0x3F, 0x40, 0x40, 0x40, 0x3F};
        case 'V': return {0x1F, 0x20, 0x40, 0x20, 0x1F};
        case 'W': return {0x3F, 0x40, 0x38, 0x40, 0x3F};
        case 'X': return {0x63, 0x14, 0x08, 0x14, 0x63};
        case 'Y': return {0x07, 0x08, 0x70, 0x08, 0x07};
        case 'Z': return {0x61, 0x51, 0x49, 0x45, 0x43};
        case ':': return {0x00, 0x36, 0x36, 0x00, 0x00};
        case '.': return {0x00, 0x60, 0x60, 0x00, 0x00};
        case '/': return {0x20, 0x10, 0x08, 0x04, 0x02};
        case '-': return {0x08, 0x08, 0x08, 0x08, 0x08};
        case '_': return {0x40, 0x40, 0x40, 0x40, 0x40};
        case '>': return {0x00, 0x41, 0x22, 0x14, 0x08};
        case '!': return {0x00, 0x00, 0x5F, 0x00, 0x00};
        default:  return {0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

std::size_t appendU32(char* dst, std::size_t cap, std::size_t pos, std::uint32_t v) noexcept {
    char tmp[12];
    std::size_t n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < sizeof(tmp));
    while (n > 0u && pos < cap) dst[pos++] = tmp[--n];
    return pos;
}

std::size_t appendLit(char* dst, std::size_t cap, std::size_t pos, std::string_view sv) noexcept {
    for (char c : sv) {
        if (pos >= cap) break;
        dst[pos++] = c;
    }
    return pos;
}

} // namespace

void OledFramebuffer::setPixel(std::size_t x, std::size_t y, bool on) noexcept {
    if (x >= kWidth || y >= kHeight) return;
    const std::size_t idx = (y / 8u) * kWidth + x;
    const std::uint8_t mask = static_cast<std::uint8_t>(1u << (y & 7u));
    if (on) pixels_[idx] |= mask;
    else pixels_[idx] &= static_cast<std::uint8_t>(~mask);
}

bool OledFramebuffer::getPixel(std::size_t x, std::size_t y) const noexcept {
    if (x >= kWidth || y >= kHeight) return false;
    const std::size_t idx = (y / 8u) * kWidth + x;
    return (pixels_[idx] & static_cast<std::uint8_t>(1u << (y & 7u))) != 0u;
}

void OledFramebuffer::drawHorizontalLine(std::size_t y, std::size_t x0, std::size_t x1) noexcept {
    const std::size_t end = std::min(x1, kWidth);
    for (std::size_t x = x0; x < end; ++x) setPixel(x, y, true);
}

void OledFramebuffer::invertRowBand(std::size_t yStart, std::size_t height) noexcept {
    const std::size_t yEnd = std::min(yStart + height, kHeight);
    for (std::size_t y = yStart; y < yEnd; ++y) {
        for (std::size_t x = 0; x < kWidth; ++x) setPixel(x, y, !getPixel(x, y));
    }
}

void OledFramebuffer::drawText(std::size_t x, std::size_t y, std::string_view text) noexcept {
    std::size_t cx = x;
    for (char ch : text) {
        if (cx + 5u > kWidth) break;
        const auto cols = glyphFor(ch);
        for (std::size_t col = 0; col < 5u; ++col) {
            for (std::size_t row = 0; row < 7u; ++row) {
                if ((cols[col] & static_cast<std::uint8_t>(1u << row)) != 0u) {
                    setPixel(cx + col, y + row, true);
                }
            }
        }
        cx += 6u;
    }
}

void renderOledStatusScreen(OledFramebuffer& fb, const OledStatusSnapshot& snap) noexcept {
    fb.clear();
    fb.drawText(2, 1, snap.popupNotice.empty() ? snap.songName : snap.popupNotice);
    fb.drawHorizontalLine(10);

    char line1[24]{};
    std::size_t p1 = 0;
    p1 = appendLit(line1, sizeof(line1), p1, "BPM:");
    p1 = appendU32(line1, sizeof(line1), p1, snap.bpm);
    p1 = appendLit(line1, sizeof(line1), p1, snap.playing ? " PLAY " : " STOP ");
    p1 = appendLit(line1, sizeof(line1), p1, "S");
    p1 = appendU32(line1, sizeof(line1), p1, snap.activeSection);
    fb.drawText(2, 14, std::string_view(line1, p1));

    char line2[24]{};
    std::size_t p2 = 0;
    p2 = appendLit(line2, sizeof(line2), p2, "TRK:");
    p2 = appendU32(line2, sizeof(line2), p2, snap.trackCount);
    p2 = appendLit(line2, sizeof(line2), p2, snap.stutterActive ? " STUT " : " ");
    p2 = appendLit(line2, sizeof(line2), p2, "ISR:");
    p2 = appendU32(line2, sizeof(line2), p2, snap.maxIsrUs);
    p2 = appendLit(line2, sizeof(line2), p2, "U");
    fb.drawText(2, 25, std::string_view(line2, p2));

    char line3[24]{};
    std::size_t p3 = 0;
    p3 = appendLit(line3, sizeof(line3), p3, snap.sdMounted ? "SD:/DELUGE_DDD" : "NO SD CARD");
    if (snap.xrunCount > 0u) {
        p3 = appendLit(line3, sizeof(line3), p3, " X:");
        p3 = appendU32(line3, sizeof(line3), p3, snap.xrunCount);
    }
    fb.drawText(2, 37, std::string_view(line3, p3));
}

void renderOledSongBrowser(
    OledFramebuffer& fb,
    std::span<const std::string_view> songNames,
    std::size_t selectedIndex) noexcept {
    fb.clear();
    fb.drawText(2, 1, "LOAD /SONGS RO");
    fb.drawHorizontalLine(10);
    if (songNames.empty()) {
        fb.drawText(2, 20, "NO SONGS FOUND");
        return;
    }
    const std::size_t clampedSel = std::min(selectedIndex, songNames.size() - 1u);
    const std::size_t firstVis = (clampedSel >= 2u) ? (clampedSel - 1u) : 0u;
    for (std::size_t row = 0; row < 3u && (firstVis + row) < songNames.size(); ++row) {
        const std::size_t idx = firstVis + row;
        const std::size_t y = 13u + row * 11u;
        if (idx == clampedSel) fb.drawText(1, y + 1u, ">");
        fb.drawText(8, y + 1u, songNames[idx]);
        if (idx == clampedSel) fb.invertRowBand(y, 10u);
    }
}

} // namespace deluge::adapters::ui
