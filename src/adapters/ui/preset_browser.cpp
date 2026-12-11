// SPDX-License-Identifier: GPL-3.0-or-later
#include "preset_browser.hpp"
#include <algorithm>

namespace deluge::adapters::ui {

void OledPresetBrowser::setCategory(BrowserCategory cat) noexcept {
    category_ = cat;
    selected_ = 0u;
}

void OledPresetBrowser::cycleCategory() noexcept {
    category_ = static_cast<BrowserCategory>((static_cast<std::uint8_t>(category_) + 1u) % 4u);
    selected_ = 0u;
}

bool OledPresetBrowser::addEntry(std::string_view name) noexcept {
    if (count_ >= kMaxEntries || name.empty()) return false;
    const std::size_t len = std::min<std::size_t>(name.size(), kMaxNameLen - 1u);
    for (std::size_t i = 0; i < len; ++i) entries_[count_][i] = name[i];
    entries_[count_][len] = '\0';
    lengths_[count_] = static_cast<std::uint8_t>(len);
    ++count_;
    return true;
}

void OledPresetBrowser::scroll(std::int32_t delta) noexcept {
    if (count_ == 0u || delta == 0) return;
    const auto cur = static_cast<std::int64_t>(selected_);
    const auto n = static_cast<std::int64_t>(count_);
    selected_ = static_cast<std::size_t>(((cur + delta) % n + n) % n);
}

std::string_view OledPresetBrowser::selectedName() const noexcept {
    if (count_ == 0u || selected_ >= count_) return {};
    return std::string_view(entries_[selected_].data(), lengths_[selected_]);
}

std::string_view OledPresetBrowser::categoryDirectory(BrowserCategory cat) noexcept {
    switch (cat) {
    case BrowserCategory::Songs: return "/SONGS";
    case BrowserCategory::Synths: return "/SYNTHS";
    case BrowserCategory::Kits: return "/KITS";
    case BrowserCategory::Samples: return "/SAMPLES";
    }
    return "/SONGS";
}

void OledPresetBrowser::renderToOled(OledFramebuffer& fb) const noexcept {
    fb.clear();
    fb.drawText(2u, 1u, categoryDirectory(category_));
    fb.invertRowBand(0u, 10u);
    if (count_ == 0u) {
        fb.drawText(4u, 20u, "(NO FILES)");
        return;
    }
    const std::size_t first = (selected_ >= 3u) ? (selected_ - 2u) : 0u;
    for (std::size_t row = 0; row < 4u && (first + row) < count_; ++row) {
        const std::size_t idx = first + row;
        const std::size_t y = 12u + row * 9u;
        fb.drawText(3u, y, std::string_view(entries_[idx].data(), lengths_[idx]));
        if (idx == selected_) fb.invertRowBand(y - 1u, 9u);
    }
}

} // namespace deluge::adapters::ui
