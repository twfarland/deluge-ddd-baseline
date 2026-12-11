// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_cc_clock_sync.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::adapters::io {

// --- MidiCcLearnTable ---

void MidiCcLearnTable::armLearn(std::uint8_t trackIndex, CcTargetParam param) noexcept {
    learning_ = true;
    armedTrack_ = trackIndex;
    armedParam_ = param;
}

void MidiCcLearnTable::clearAll() noexcept {
    for (auto& b : bindings_) b.active = false;
    learning_ = false;
}

std::size_t MidiCcLearnTable::bindingCount() const noexcept {
    std::size_t n = 0u;
    for (const auto& b : bindings_) if (b.active) ++n;
    return n;
}

std::optional<CcMappedAction> MidiCcLearnTable::processCc(
    std::uint8_t channel, std::uint8_t cc, std::uint8_t value) noexcept {
    const std::uint8_t ch = static_cast<std::uint8_t>(channel & 0x0Fu);
    const std::uint8_t c = static_cast<std::uint8_t>(cc & 0x7Fu);
    const float norm = static_cast<float>(value & 0x7Fu) / 127.0f;

    if (learning_) {
        learning_ = false;
        std::size_t slot = kMaxBindings;
        for (std::size_t i = 0; i < kMaxBindings; ++i) {
            if (bindings_[i].active && bindings_[i].channel == ch && bindings_[i].cc == c) {
                slot = i;
                break;
            }
            if (!bindings_[i].active && slot == kMaxBindings) slot = i;
        }
        if (slot < kMaxBindings) {
            bindings_[slot] = CcBinding{true, ch, c, armedTrack_, armedParam_};
        }
        return CcMappedAction{armedTrack_, armedParam_, norm};
    }

    for (const auto& b : bindings_) {
        if (b.active && b.channel == ch && b.cc == c) {
            return CcMappedAction{b.trackIndex, b.param, norm};
        }
    }
    return std::nullopt;
}

// --- ExternalMidiClockFollower ---

void ExternalMidiClockFollower::reset() noexcept {
    hasPrevPulse_ = false;
    prevPulseFrame_ = 0u;
    deltaCount_ = 0u;
    deltaCursor_ = 0u;
}

ClockFollowerAction ExternalMidiClockFollower::onRealtimeEvent(
    const DinMidiEvent& ev, std::uint64_t sampleFrame, std::uint32_t sampleRate) noexcept {
    ClockFollowerAction out{};
    if (!enabled_ || sampleRate == 0u) return out;

    if (ev.kind == DinMidiEventKind::Start || ev.kind == DinMidiEventKind::Continue) {
        out.startTransport = true;
        hasPrevPulse_ = false;
        deltaCount_ = 0u;
        return out;
    }
    if (ev.kind == DinMidiEventKind::Stop) {
        out.stopTransport = true;
        hasPrevPulse_ = false;
        return out;
    }
    if (ev.kind == DinMidiEventKind::ClockPulse) {
        if (hasPrevPulse_ && sampleFrame > prevPulseFrame_) {
            const std::uint64_t delta = sampleFrame - prevPulseFrame_;
            recentDeltas_[deltaCursor_] = delta;
            deltaCursor_ = (deltaCursor_ + 1u) % recentDeltas_.size();
            if (deltaCount_ < recentDeltas_.size()) ++deltaCount_;
            std::uint64_t sum = 0u;
            for (std::size_t i = 0; i < deltaCount_; ++i) sum += recentDeltas_[i];
            const double avgDelta = static_cast<double>(sum) / static_cast<double>(deltaCount_);
            if (avgDelta > 1.0) {
                // 24 PPQN -> 1 quarter note = 24 * avgDelta frames -> BPM = 60 * sr / (24 * avgDelta)
                const double bpm = (60.0 * static_cast<double>(sampleRate)) / (24.0 * avgDelta);
                out.updatedBpm = static_cast<std::uint16_t>(std::clamp(static_cast<int>(bpm + 0.5), 20, 300));
            }
        }
        hasPrevPulse_ = true;
        prevPulseFrame_ = sampleFrame;
    }
    return out;
}

// --- CvCalibrationProfile ---

std::uint16_t CvCalibrationProfile::midiPitchToDacCode(std::uint8_t cvChannel, std::int32_t midiPitch) const noexcept {
    const std::size_t idx = (cvChannel >= 1u) ? 1u : 0u;
    const float vpo = std::clamp(voltsPerOctave[idx], 0.90f, 1.10f);
    const float offsetSemi = static_cast<float>(std::clamp<int>(centsOffset[idx], -1200, 1200)) / 100.0f;
    // Reference C0 (MIDI 12) = 0V, 10V full-scale 16-bit DAC (0..65535).
    const float volts = std::clamp(((static_cast<float>(midiPitch) + offsetSemi - 12.0f) / 12.0f) * vpo, 0.0f, 10.0f);
    return static_cast<std::uint16_t>(std::clamp<int>(static_cast<int>(volts * 6553.5f + 0.5f), 0, 65535));
}

bool CvCalibrationProfile::isGateSTrig(std::uint8_t gateIndex) const noexcept {
    if (gateIndex >= 4u) return false;
    return ((static_cast<unsigned>(gateSTrigMask) >> gateIndex) & 1u) != 0u;
}

// --- UsbMidiPacketCodec ---

std::optional<std::uint32_t> encodeUsbMidiPacket(const DinMidiEvent& ev, std::uint8_t cable) noexcept {
    const std::uint8_t cab = static_cast<std::uint8_t>((cable & 0x0Fu) << 4u);
    std::uint8_t cin = 0u, b1 = 0u, b2 = 0u, b3 = 0u;
    switch (ev.kind) {
    case DinMidiEventKind::NoteOff:
        cin = 0x08u; b1 = static_cast<std::uint8_t>(0x80u | (ev.channel & 0x0Fu));
        b2 = static_cast<std::uint8_t>(ev.data1 & 0x7Fu); b3 = static_cast<std::uint8_t>(ev.data2 & 0x7Fu);
        break;
    case DinMidiEventKind::NoteOn:
        cin = 0x09u; b1 = static_cast<std::uint8_t>(0x90u | (ev.channel & 0x0Fu));
        b2 = static_cast<std::uint8_t>(ev.data1 & 0x7Fu); b3 = static_cast<std::uint8_t>(ev.data2 & 0x7Fu);
        break;
    case DinMidiEventKind::ControlChange:
        cin = 0x0Bu; b1 = static_cast<std::uint8_t>(0xB0u | (ev.channel & 0x0Fu));
        b2 = static_cast<std::uint8_t>(ev.data1 & 0x7Fu); b3 = static_cast<std::uint8_t>(ev.data2 & 0x7Fu);
        break;
    case DinMidiEventKind::ClockPulse: cin = 0x0Fu; b1 = 0xF8u; break;
    case DinMidiEventKind::Start: cin = 0x0Fu; b1 = 0xFAu; break;
    case DinMidiEventKind::Continue: cin = 0x0Fu; b1 = 0xFBu; break;
    case DinMidiEventKind::Stop: cin = 0x0Fu; b1 = 0xFCu; break;
    default: return std::nullopt;
    }
    return static_cast<std::uint32_t>(cab | cin) |
           (static_cast<std::uint32_t>(b1) << 8u) |
           (static_cast<std::uint32_t>(b2) << 16u) |
           (static_cast<std::uint32_t>(b3) << 24u);
}

std::optional<DinMidiEvent> decodeUsbMidiPacket(std::uint32_t packet) noexcept {
    const std::uint8_t cin = static_cast<std::uint8_t>(packet & 0x0Fu);
    const std::uint8_t b1 = static_cast<std::uint8_t>((packet >> 8u) & 0xFFu);
    const std::uint8_t b2 = static_cast<std::uint8_t>((packet >> 16u) & 0x7Fu);
    const std::uint8_t b3 = static_cast<std::uint8_t>((packet >> 24u) & 0x7Fu);
    const std::uint8_t ch = static_cast<std::uint8_t>(b1 & 0x0Fu);

    if (cin == 0x08u) return DinMidiEvent{DinMidiEventKind::NoteOff, ch, b2, b3};
    if (cin == 0x09u) {
        return DinMidiEvent{b3 == 0u ? DinMidiEventKind::NoteOff : DinMidiEventKind::NoteOn, ch, b2, b3};
    }
    if (cin == 0x0Bu) return DinMidiEvent{DinMidiEventKind::ControlChange, ch, b2, b3};
    if (cin == 0x0Fu) {
        if (b1 == 0xF8u) return DinMidiEvent{DinMidiEventKind::ClockPulse, 0u, 0u, 0u};
        if (b1 == 0xFAu) return DinMidiEvent{DinMidiEventKind::Start, 0u, 0u, 0u};
        if (b1 == 0xFBu) return DinMidiEvent{DinMidiEventKind::Continue, 0u, 0u, 0u};
        if (b1 == 0xFCu) return DinMidiEvent{DinMidiEventKind::Stop, 0u, 0u, 0u};
    }
    return std::nullopt;
}

} // namespace deluge::adapters::io
