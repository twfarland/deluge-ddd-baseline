// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "deluge_ui_controller.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace deluge::adapters::ui {

// Official 4.1.4 backlit hardware buttons driven via the PIC UART LED command byte stream.
enum class DelugeButtonLed : std::uint8_t {
    Play = 0,
    Record = 1,
    Shift = 2,
    Load = 3,
    Save = 4,
    Song = 5,
    Clip = 6,
    Keyboard = 7,
    AffectEntire = 8,
    Triplets = 9,
    Back = 10,
    Select = 11,
    Count = 12
};

struct ButtonLedSnapshot final {
    bool playing{false};
    bool recording{false};
    bool shiftHeld{false};
    bool browserOpen{false};
    bool savingActive{false};
    OfficialViewMode viewMode{OfficialViewMode::SongView};
    bool affectEntire{false};
    bool stutterActive{false};
    bool menuOpen{false};
};

// Pure, zero-allocation Official 4.1.4 button LED feedback matrix.
// Computes minimal PIC UART diff bytes (kPicSetLedOn/Off + ledIndex) so only changed LEDs are transmitted.
class ButtonLedMatrix final {
public:
    static constexpr std::size_t kLedCount = static_cast<std::size_t>(DelugeButtonLed::Count);
    static constexpr std::uint8_t kPicSetLedOff = 152u;
    static constexpr std::uint8_t kPicSetLedOn = 188u;

    [[nodiscard]] static constexpr std::uint8_t picLedIndex(DelugeButtonLed led) noexcept {
        switch (led) {
            case DelugeButtonLed::Play: return static_cast<std::uint8_t>(3u * 9u + 8u);
            case DelugeButtonLed::Record: return static_cast<std::uint8_t>(2u * 9u + 8u);
            case DelugeButtonLed::Shift: return static_cast<std::uint8_t>(0u * 9u + 8u);
            case DelugeButtonLed::Load: return static_cast<std::uint8_t>(1u * 9u + 6u);
            case DelugeButtonLed::Save: return static_cast<std::uint8_t>(3u * 9u + 6u);
            case DelugeButtonLed::Song: return static_cast<std::uint8_t>(0u * 9u + 7u);
            case DelugeButtonLed::Clip: return static_cast<std::uint8_t>(0u * 9u + 6u);
            case DelugeButtonLed::Keyboard: return static_cast<std::uint8_t>(2u * 9u + 5u);
            case DelugeButtonLed::AffectEntire: return static_cast<std::uint8_t>(1u * 9u + 5u);
            case DelugeButtonLed::Triplets: return static_cast<std::uint8_t>(1u * 9u + 8u);
            case DelugeButtonLed::Back: return static_cast<std::uint8_t>(1u * 9u + 7u);
            case DelugeButtonLed::Select: return static_cast<std::uint8_t>(3u * 9u + 4u);
            case DelugeButtonLed::Count: return 0u;
        }
        return 0u;
    }

    static std::array<bool, kLedCount> evaluateStates(const ButtonLedSnapshot& snap) noexcept;

    std::size_t computePicDiffBytes(
        const ButtonLedSnapshot& snap, std::span<std::uint8_t> outBytes) noexcept;

    void invalidateAll() noexcept { initialized_ = false; }
    [[nodiscard]] bool isLit(DelugeButtonLed led) const noexcept;

private:
    std::array<bool, kLedCount> lastState_{};
    bool initialized_{false};
};

} // namespace deluge::adapters::ui
