// SPDX-License-Identifier: GPL-3.0-or-later
#include "button_led_matrix.hpp"

namespace deluge::adapters::ui {

std::array<bool, ButtonLedMatrix::kLedCount> ButtonLedMatrix::evaluateStates(
    const ButtonLedSnapshot& snap) noexcept {
    std::array<bool, kLedCount> states{};
    states[static_cast<std::size_t>(DelugeButtonLed::Play)] = snap.playing;
    states[static_cast<std::size_t>(DelugeButtonLed::Record)] = snap.recording;
    states[static_cast<std::size_t>(DelugeButtonLed::Shift)] = snap.shiftHeld;
    states[static_cast<std::size_t>(DelugeButtonLed::Load)] = snap.browserOpen;
    states[static_cast<std::size_t>(DelugeButtonLed::Save)] = snap.savingActive;
    states[static_cast<std::size_t>(DelugeButtonLed::Song)] =
        (snap.viewMode == OfficialViewMode::SongView || snap.viewMode == OfficialViewMode::ArrangerView);
    states[static_cast<std::size_t>(DelugeButtonLed::Clip)] =
        (snap.viewMode == OfficialViewMode::ClipView);
    states[static_cast<std::size_t>(DelugeButtonLed::Keyboard)] =
        (snap.viewMode == OfficialViewMode::KeyboardView);
    states[static_cast<std::size_t>(DelugeButtonLed::AffectEntire)] = snap.affectEntire;
    states[static_cast<std::size_t>(DelugeButtonLed::Triplets)] = snap.stutterActive;
    states[static_cast<std::size_t>(DelugeButtonLed::Back)] = snap.menuOpen || snap.browserOpen;
    states[static_cast<std::size_t>(DelugeButtonLed::Select)] = snap.menuOpen;
    return states;
}

std::size_t ButtonLedMatrix::computePicDiffBytes(
    const ButtonLedSnapshot& snap, std::span<std::uint8_t> outBytes) noexcept {
    const auto next = evaluateStates(snap);
    std::size_t written = 0u;
    for (std::size_t i = 0; i < kLedCount; ++i) {
        if (initialized_ && next[i] == lastState_[i]) continue;
        if (written >= outBytes.size()) break;
        const auto led = static_cast<DelugeButtonLed>(i);
        const std::uint8_t base = next[i] ? kPicSetLedOn : kPicSetLedOff;
        outBytes[written++] = static_cast<std::uint8_t>(base + picLedIndex(led));
        lastState_[i] = next[i];
    }
    if (written == kLedCount || initialized_) initialized_ = true;
    return written;
}

bool ButtonLedMatrix::isLit(DelugeButtonLed led) const noexcept {
    const auto idx = static_cast<std::size_t>(led);
    return idx < kLedCount && lastState_[idx];
}

} // namespace deluge::adapters::ui
