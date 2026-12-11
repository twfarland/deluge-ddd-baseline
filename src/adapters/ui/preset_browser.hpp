// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "oled_framebuffer.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace deluge::adapters::ui {

enum class BrowserCategory : std::uint8_t { Songs = 0, Synths = 1, Kits = 2, Samples = 3 };

// Zero-allocation OLED preset & file browser controller (Official 4.1.4 Ch 2, 4, 5).
class OledPresetBrowser final {
public:
    static constexpr std::size_t kMaxEntries = 64;
    static constexpr std::size_t kMaxNameLen = 32;

    void setCategory(BrowserCategory cat) noexcept;
    [[nodiscard]] BrowserCategory category() const noexcept { return category_; }
    void cycleCategory() noexcept;

    void clearEntries() noexcept { count_ = 0u; selected_ = 0u; }
    bool addEntry(std::string_view name) noexcept;
    void scroll(std::int32_t delta) noexcept;

    [[nodiscard]] std::size_t count() const noexcept { return count_; }
    [[nodiscard]] std::size_t selectedIndex() const noexcept { return selected_; }
    [[nodiscard]] std::string_view selectedName() const noexcept;
    [[nodiscard]] static std::string_view categoryDirectory(BrowserCategory cat) noexcept;

    void renderToOled(OledFramebuffer& fb) const noexcept;

private:
    BrowserCategory category_{BrowserCategory::Songs};
    std::array<std::array<char, kMaxNameLen>, kMaxEntries> entries_{};
    std::array<std::uint8_t, kMaxEntries> lengths_{};
    std::size_t count_{0};
    std::size_t selected_{0};
};

} // namespace deluge::adapters::ui
