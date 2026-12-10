// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "arpeggiator.hpp"
#include "musical_feel.hpp"
#include "oled_framebuffer.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace deluge::adapters::ui {

// Official 4.1.4 OLED parameter menu items (Guidebook Ch. 4, 5, 6, 11, 14).
enum class OledMenuItemId : std::uint8_t {
    LpfCutoff = 0,
    LpfResonance,
    HpfCutoff,
    HpfResonance,
    UnisonNum,
    RingModMix,
    Portamento,
    DelaySend,
    ReverbSend,
    SidechainSend,
    ArpMode,
    ArpOctaves,
    ArpRate,
    SwingAmount,
    ScalePreset,
    RootNote,
    InKeyMode,
    Metronome,
    Count
};

struct OledMenuSnapshot final {
    std::uint8_t lpfCutoff50{36};     // Official Deluge 0..50 display scale
    std::uint8_t lpfRes50{9};         // 0..50
    std::uint8_t hpfCutoff50{0};      // 0..50
    std::uint8_t hpfRes50{0};         // 0..50
    std::uint8_t unisonNum{1};        // 1..8
    std::uint8_t ringMod50{0};        // 0..50
    std::uint8_t portamento50{0};     // 0..50
    std::uint8_t delaySend50{8};      // 0..50
    std::uint8_t reverbSend50{10};    // 0..50
    std::uint8_t sidechainSend50{0};  // 0..50
    core::ArpMode arpMode{core::ArpMode::Off};
    std::uint8_t arpOctaves{1};       // 1..4
    std::uint8_t arpRateTicks{6};     // 3, 6, 12, 24
    std::int8_t swingAmount{0};       // -49..+49
    core::ScalePreset scalePreset{core::ScalePreset::Major};
    std::uint8_t rootNote{0};         // 0..11 (C..B)
    bool inKeyMode{true};
    bool metronomeEnabled{false};
};

// Zero-allocation pure Official 4.1.4 OLED Menu Navigator & Value Editor.
class OledMenuController final {
public:
    [[nodiscard]] bool isOpen() const noexcept { return open_; }
    [[nodiscard]] bool isEditingValue() const noexcept { return editingValue_; }
    [[nodiscard]] OledMenuItemId selectedItem() const noexcept {
        return static_cast<OledMenuItemId>(selectedIndex_);
    }

    void open() noexcept { open_ = true; editingValue_ = false; }
    void close() noexcept { open_ = false; editingValue_ = false; }

    // Select encoder push: enters value edit, or commits & exits value edit.
    void pressSelect() noexcept {
        if (!open_) { open_ = true; editingValue_ = false; return; }
        editingValue_ = !editingValue_;
    }

    // Back button: exits value edit first, then closes menu.
    void pressBack() noexcept {
        if (editingValue_) editingValue_ = false;
        else open_ = false;
    }

    // Select encoder turn: scrolls menu list OR adjusts the focused parameter in `params`.
    // Returns the modified item ID when a parameter changed.
    std::optional<OledMenuItemId> turnSelect(int delta, OledMenuSnapshot& params) noexcept;

    // Pure zero-allocation 128x48 SSD1309 menu screen renderer.
    void render(OledFramebuffer& fb, const OledMenuSnapshot& params) const noexcept;

private:
    bool open_{false};
    bool editingValue_{false};
    std::uint8_t selectedIndex_{0};
};

[[nodiscard]] std::string_view oledMenuItemLabel(OledMenuItemId id) noexcept;
[[nodiscard]] std::string_view scalePresetShortName(core::ScalePreset preset) noexcept;
[[nodiscard]] std::string_view rootNoteName(std::uint8_t rootNote) noexcept;

} // namespace deluge::adapters::ui
