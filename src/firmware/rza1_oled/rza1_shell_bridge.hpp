// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "deluge_ui_controller.hpp"
#include "platform_shell.hpp"
#include <algorithm>
#include <cstdint>

namespace deluge::firmware::rza1 {

inline void applyMenuItemToShell(
    adapters::platform::DelugeApplicationShell& shell,
    adapters::ui::DelugeUiController& uiCtrl,
    std::uint8_t selectedTrackIdx,
    adapters::ui::OledMenuItemId item,
    const adapters::ui::OledMenuSnapshot& p) noexcept {
    namespace platform = adapters::platform;
    namespace ui = adapters::ui;
    const auto tid = shell.trackIdAt(selectedTrackIdx) ? shell.trackIdAt(selectedTrackIdx)->value() : 1u;
    if (item == ui::OledMenuItemId::LpfCutoff || item == ui::OledMenuItemId::LpfResonance
        || item == ui::OledMenuItemId::HpfCutoff || item == ui::OledMenuItemId::HpfResonance) {
        (void)shell.enqueueIsrCommand(platform::SetTrackDualFilterCmd{
            tid, static_cast<float>(p.lpfCutoff50) / 50.0f, static_cast<float>(p.lpfRes50) / 55.0f,
            static_cast<float>(p.hpfCutoff50) / 50.0f, static_cast<float>(p.hpfRes50) / 55.0f});
    } else if (item == ui::OledMenuItemId::UnisonNum || item == ui::OledMenuItemId::RingModMix
               || item == ui::OledMenuItemId::Portamento) {
        (void)shell.enqueueIsrCommand(platform::SetTrackSynthParamsCmd{
            tid, p.unisonNum, static_cast<float>(p.ringMod50) / 50.0f,
            static_cast<float>(p.portamento50) / 50.0f * 0.8f});
    } else if (item == ui::OledMenuItemId::DelaySend || item == ui::OledMenuItemId::ReverbSend) {
        (void)shell.enqueueIsrCommand(platform::AdjustTrackFxCmd{
            tid, static_cast<float>(p.delaySend50) / 62.5f, static_cast<float>(p.reverbSend50) / 62.5f});
    } else if (item == ui::OledMenuItemId::SidechainSend) {
        (void)shell.enqueueIsrCommand(platform::SetTrackSidechainCmd{tid, static_cast<float>(p.sidechainSend50) / 50.0f});
    } else if (item == ui::OledMenuItemId::ArpMode || item == ui::OledMenuItemId::ArpOctaves
               || item == ui::OledMenuItemId::ArpRate) {
        (void)shell.enqueueIsrCommand(platform::SetTrackArpCmd{
            tid, core::ArpConfig{p.arpMode, p.arpOctaves, p.arpRateTicks, 0.5f}});
    } else if (item == ui::OledMenuItemId::SwingAmount) {
        (void)shell.enqueueIsrCommand(platform::SetSwingCmd{p.swingAmount, 6u});
    } else if (item == ui::OledMenuItemId::Metronome) {
        (void)shell.enqueueIsrCommand(platform::SetMetronomeCmd{p.metronomeEnabled});
    } else if (item == ui::OledMenuItemId::ScalePreset || item == ui::OledMenuItemId::RootNote
               || item == ui::OledMenuItemId::InKeyMode) {
        uiCtrl.setScale(core::ScaleConfig{p.scalePreset, p.rootNote, 0x0AB5u, p.inKeyMode});
    }
}

inline void applyGoldKnobDeltasToShell(
    adapters::platform::DelugeApplicationShell& shell,
    adapters::ui::GoldKnobBank activeBank,
    bool shiftHeld,
    std::uint8_t selectedTrackIdx,
    int mod0,
    int mod1) noexcept {
    namespace platform = adapters::platform;
    namespace ui = adapters::ui;
    const auto tid = shell.trackIdAt(selectedTrackIdx);
    if (!tid) return;
    const float cut = std::clamp(shell.trackCutoffNormalized(selectedTrackIdx) + static_cast<float>(mod0) * 0.015f, 0.04f, 0.98f);
    const float res = std::clamp(shell.trackResonanceNormalized(selectedTrackIdx) + static_cast<float>(mod1) * 0.015f, 0.0f, 0.90f);
    const auto bank = shiftHeld ? ui::GoldKnobBank::FxSends : activeBank;
    if (bank == ui::GoldKnobBank::FxSends) {
        (void)shell.enqueueIsrCommand(platform::AdjustTrackFxCmd{tid->value(), cut * 0.8f, res * 0.8f});
    } else if (bank == ui::GoldKnobBank::Hpf) {
        const float hpf = std::clamp(shell.trackHpfCutoffNormalized(selectedTrackIdx) + static_cast<float>(mod0) * 0.015f, 0.0f, 0.95f);
        (void)shell.enqueueIsrCommand(platform::SetTrackDualFilterCmd{
            tid->value(), shell.trackCutoffNormalized(selectedTrackIdx), shell.trackResonanceNormalized(selectedTrackIdx), hpf, res});
    } else if (bank == ui::GoldKnobBank::SidechainDelay) {
        const float sc = std::clamp(shell.trackSidechainSend(selectedTrackIdx) + static_cast<float>(mod0) * 0.02f, 0.0f, 1.0f);
        (void)shell.enqueueIsrCommand(platform::SetTrackSidechainCmd{tid->value(), sc});
    } else {
        (void)shell.enqueueIsrCommand(platform::SetTrackFilterCmd{tid->value(), cut, res});
        if (shell.transportPlaying() && shell.resampleArmed()) {
            const auto tickMod = static_cast<std::uint32_t>(shell.transportTick().value());
            (void)shell.enqueueIsrCommand(platform::RecordAutomationCmd{tid->value(), tickMod, platform::AutomationParam::LpfCutoff, cut});
        }
    }
}

} // namespace deluge::firmware::rza1
