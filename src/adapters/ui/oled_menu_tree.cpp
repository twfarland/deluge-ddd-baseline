// SPDX-License-Identifier: GPL-3.0-or-later
#include "oled_menu_tree.hpp"
#include <algorithm>
#include <cstdio>

namespace deluge::adapters::ui {
namespace {

constexpr std::size_t kMenuItemCount = static_cast<std::size_t>(OledMenuItemId::Count);

std::uint8_t clampU8Delta(std::uint8_t cur, int delta, int lo, int hi) noexcept {
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(cur) + delta, lo, hi));
}

void formatItemValue(OledMenuItemId id, const OledMenuSnapshot& p, char* buf, std::size_t cap) noexcept {
    switch (id) {
        case OledMenuItemId::LpfCutoff: std::snprintf(buf, cap, "%u", p.lpfCutoff50); break;
        case OledMenuItemId::LpfResonance: std::snprintf(buf, cap, "%u", p.lpfRes50); break;
        case OledMenuItemId::HpfCutoff: std::snprintf(buf, cap, "%u", p.hpfCutoff50); break;
        case OledMenuItemId::HpfResonance: std::snprintf(buf, cap, "%u", p.hpfRes50); break;
        case OledMenuItemId::UnisonNum: std::snprintf(buf, cap, "%u VOX", p.unisonNum); break;
        case OledMenuItemId::RingModMix: std::snprintf(buf, cap, "%u", p.ringMod50); break;
        case OledMenuItemId::Portamento: std::snprintf(buf, cap, "%u", p.portamento50); break;
        case OledMenuItemId::DelaySend: std::snprintf(buf, cap, "%u", p.delaySend50); break;
        case OledMenuItemId::ReverbSend: std::snprintf(buf, cap, "%u", p.reverbSend50); break;
        case OledMenuItemId::SidechainSend: std::snprintf(buf, cap, "%u", p.sidechainSend50); break;
        case OledMenuItemId::ArpMode: {
            static constexpr const char* kModes[] = {"OFF", "UP", "DOWN", "BOTH", "RAND"};
            const auto i = std::min<std::size_t>(static_cast<std::size_t>(p.arpMode), 4u);
            std::snprintf(buf, cap, "%s", kModes[i]);
            break;
        }
        case OledMenuItemId::ArpOctaves: std::snprintf(buf, cap, "%u OCT", p.arpOctaves); break;
        case OledMenuItemId::ArpRate: std::snprintf(buf, cap, "%uT", p.arpRateTicks); break;
        case OledMenuItemId::SwingAmount: std::snprintf(buf, cap, "%+d", static_cast<int>(p.swingAmount)); break;
        case OledMenuItemId::ScalePreset: {
            const auto sv = scalePresetShortName(p.scalePreset);
            std::snprintf(buf, cap, "%.*s", static_cast<int>(sv.size()), sv.data());
            break;
        }
        case OledMenuItemId::RootNote: {
            const auto sv = rootNoteName(p.rootNote);
            std::snprintf(buf, cap, "%.*s", static_cast<int>(sv.size()), sv.data());
            break;
        }
        case OledMenuItemId::InKeyMode: std::snprintf(buf, cap, "%s", p.inKeyMode ? "ON" : "OFF"); break;
        case OledMenuItemId::Metronome: std::snprintf(buf, cap, "%s", p.metronomeEnabled ? "ON" : "OFF"); break;
        default: buf[0] = '\0'; break;
    }
}

} // namespace

std::string_view oledMenuItemLabel(OledMenuItemId id) noexcept {
    static constexpr std::array<std::string_view, kMenuItemCount> kLabels{{
        "LPF FREQ", "LPF RES", "HPF FREQ", "HPF RES",
        "UNISON", "RING MOD", "PORTA",
        "DELAY", "REVERB", "SIDECHN",
        "ARP MODE", "ARP OCT", "ARP RATE",
        "SWING", "SCALE", "ROOT", "IN-KEY", "METRO",
    }};
    const auto idx = static_cast<std::size_t>(id);
    return (idx < kLabels.size()) ? kLabels[idx] : "";
}

std::string_view scalePresetShortName(core::ScalePreset preset) noexcept {
    static constexpr std::array<std::string_view, 15> kNames{{
        "MAJOR", "MINOR", "DORIAN", "PHRYG", "LYDIAN", "MIXOL", "LOCRN",
        "MELMIN", "HARMIN", "PENTMJ", "PENTMN", "BLUES", "WHOLE", "CHROM", "CUSTOM",
    }};
    const auto idx = static_cast<std::size_t>(preset);
    return (idx < kNames.size()) ? kNames[idx] : "MAJOR";
}

std::string_view rootNoteName(std::uint8_t rootNote) noexcept {
    static constexpr std::array<std::string_view, 12> kNotes{{
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    }};
    return kNotes[rootNote % 12u];
}

std::optional<OledMenuItemId> OledMenuController::turnSelect(int delta, OledMenuSnapshot& params) noexcept {
    if (!open_ || delta == 0) return std::nullopt;
    if (!editingValue_) {
        const int n = static_cast<int>(kMenuItemCount);
        const int next = (static_cast<int>(selectedIndex_) + (delta % n) + n) % n;
        selectedIndex_ = static_cast<std::uint8_t>(next);
        return std::nullopt;
    }
    const auto id = static_cast<OledMenuItemId>(selectedIndex_);
    switch (id) {
        case OledMenuItemId::LpfCutoff: params.lpfCutoff50 = clampU8Delta(params.lpfCutoff50, delta, 1, 50); break;
        case OledMenuItemId::LpfResonance: params.lpfRes50 = clampU8Delta(params.lpfRes50, delta, 0, 50); break;
        case OledMenuItemId::HpfCutoff: params.hpfCutoff50 = clampU8Delta(params.hpfCutoff50, delta, 0, 50); break;
        case OledMenuItemId::HpfResonance: params.hpfRes50 = clampU8Delta(params.hpfRes50, delta, 0, 50); break;
        case OledMenuItemId::UnisonNum: params.unisonNum = clampU8Delta(params.unisonNum, delta, 1, 8); break;
        case OledMenuItemId::RingModMix: params.ringMod50 = clampU8Delta(params.ringMod50, delta, 0, 50); break;
        case OledMenuItemId::Portamento: params.portamento50 = clampU8Delta(params.portamento50, delta, 0, 50); break;
        case OledMenuItemId::DelaySend: params.delaySend50 = clampU8Delta(params.delaySend50, delta, 0, 50); break;
        case OledMenuItemId::ReverbSend: params.reverbSend50 = clampU8Delta(params.reverbSend50, delta, 0, 50); break;
        case OledMenuItemId::SidechainSend: params.sidechainSend50 = clampU8Delta(params.sidechainSend50, delta, 0, 50); break;
        case OledMenuItemId::ArpMode: {
            const int m = (static_cast<int>(params.arpMode) + (delta % 5) + 5) % 5;
            params.arpMode = static_cast<core::ArpMode>(m);
            break;
        }
        case OledMenuItemId::ArpOctaves: params.arpOctaves = clampU8Delta(params.arpOctaves, delta, 1, 4); break;
        case OledMenuItemId::ArpRate: {
            static constexpr std::array<std::uint8_t, 4> kRates{{3u, 6u, 12u, 24u}};
            int curIdx = 1;
            for (int i = 0; i < 4; ++i) if (kRates[static_cast<std::size_t>(i)] == params.arpRateTicks) curIdx = i;
            params.arpRateTicks = kRates[static_cast<std::size_t>(std::clamp(curIdx + delta, 0, 3))];
            break;
        }
        case OledMenuItemId::SwingAmount:
            params.swingAmount = static_cast<std::int8_t>(std::clamp(static_cast<int>(params.swingAmount) + delta, -49, 49));
            break;
        case OledMenuItemId::ScalePreset: {
            const int s = (static_cast<int>(params.scalePreset) + (delta % 14) + 14) % 14;
            params.scalePreset = static_cast<core::ScalePreset>(s);
            break;
        }
        case OledMenuItemId::RootNote:
            params.rootNote = static_cast<std::uint8_t>((static_cast<int>(params.rootNote) + (delta % 12) + 12) % 12);
            break;
        case OledMenuItemId::InKeyMode: params.inKeyMode = !params.inKeyMode; break;
        case OledMenuItemId::Metronome: params.metronomeEnabled = !params.metronomeEnabled; break;
        default: break;
    }
    return id;
}

void OledMenuController::render(OledFramebuffer& fb, const OledMenuSnapshot& params) const noexcept {
    fb.clear();
    const auto sel = static_cast<OledMenuItemId>(selectedIndex_);
    if (editingValue_) {
        fb.drawText(2u, 1u, oledMenuItemLabel(sel));
        fb.drawHorizontalLine(10u);
        char valBuf[20]{};
        formatItemValue(sel, params, valBuf, sizeof(valBuf));
        fb.drawText(10u, 20u, valBuf);
        fb.drawText(2u, 38u, "TURN:ADJ PUSH:OK");
        return;
    }

    fb.drawText(2u, 1u, "4.1 SOUND/SONG MENU");
    fb.drawHorizontalLine(10u);
    const std::size_t windowStart = (selectedIndex_ > 0u) ? static_cast<std::size_t>(selectedIndex_ - 1u) : 0u;
    for (std::size_t row = 0u; row < 3u; ++row) {
        const std::size_t idx = windowStart + row;
        if (idx >= kMenuItemCount) break;
        const auto id = static_cast<OledMenuItemId>(idx);
        const std::size_t y = 13u + row * 11u;
        fb.drawText(3u, y + 1u, oledMenuItemLabel(id));
        char valBuf[16]{};
        formatItemValue(id, params, valBuf, sizeof(valBuf));
        fb.drawText(74u, y + 1u, valBuf);
        if (idx == selectedIndex_) fb.invertRowBand(y, 10u);
    }
}

} // namespace deluge::adapters::ui
