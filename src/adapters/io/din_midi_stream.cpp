// SPDX-License-Identifier: GPL-3.0-or-later
#include "din_midi_stream.hpp"

namespace deluge::adapters::io {

void DinMidiByteParser::reset() noexcept {
    runningStatus_ = 0u;
    data0_ = 0u;
    dataCount_ = 0u;
    inSysEx_ = false;
}

std::uint8_t DinMidiByteParser::expectedDataBytes(std::uint8_t status) noexcept {
    const std::uint8_t hi = status & 0xF0u;
    if (hi == 0xC0u || hi == 0xD0u) return 1u;
    if (hi == 0x80u || hi == 0x90u || hi == 0xA0u || hi == 0xB0u || hi == 0xE0u) return 2u;
    if (status == 0xF1u || status == 0xF3u) return 1u;
    if (status == 0xF2u) return 2u;
    return 0u;
}

std::optional<DinMidiEvent> DinMidiByteParser::feed(std::uint8_t byte) noexcept {
    // System Real-Time messages (0xF8..0xFF) can be interleaved anywhere without altering running status.
    if (byte >= 0xF8u) {
        switch (byte) {
            case 0xF8u: return DinMidiEvent{DinMidiEventKind::ClockPulse, 0u, 0u, 0u};
            case 0xFAu: return DinMidiEvent{DinMidiEventKind::Start, 0u, 0u, 0u};
            case 0xFBu: return DinMidiEvent{DinMidiEventKind::Continue, 0u, 0u, 0u};
            case 0xFCu: return DinMidiEvent{DinMidiEventKind::Stop, 0u, 0u, 0u};
            default: return std::nullopt;
        }
    }

    if ((byte & 0x80u) != 0u) {
        if (byte == 0xF0u) {
            inSysEx_ = true;
            runningStatus_ = 0u;
            dataCount_ = 0u;
            return std::nullopt;
        }
        if (byte == 0xF7u) {
            inSysEx_ = false;
            runningStatus_ = 0u;
            dataCount_ = 0u;
            return std::nullopt;
        }
        inSysEx_ = false;
        runningStatus_ = (byte < 0xF0u) ? byte : 0u;
        dataCount_ = 0u;
        return std::nullopt;
    }

    if (inSysEx_ || runningStatus_ == 0u) {
        return std::nullopt;
    }

    const std::uint8_t needed = expectedDataBytes(runningStatus_);
    if (needed == 0u) return std::nullopt;

    if (needed == 1u) {
        dataCount_ = 0u;
        return std::nullopt;
    }

    if (dataCount_ == 0u) {
        data0_ = byte;
        dataCount_ = 1u;
        return std::nullopt;
    }

    const std::uint8_t d1 = data0_;
    const std::uint8_t d2 = byte;
    dataCount_ = 0u;

    const std::uint8_t hi = runningStatus_ & 0xF0u;
    const std::uint8_t ch = runningStatus_ & 0x0Fu;
    if (hi == 0x90u) {
        if (d2 == 0u) return DinMidiEvent{DinMidiEventKind::NoteOff, ch, d1, 0u};
        return DinMidiEvent{DinMidiEventKind::NoteOn, ch, d1, d2};
    }
    if (hi == 0x80u) {
        return DinMidiEvent{DinMidiEventKind::NoteOff, ch, d1, d2};
    }
    if (hi == 0xB0u) {
        return DinMidiEvent{DinMidiEventKind::ControlChange, ch, d1, d2};
    }
    return std::nullopt;
}

} // namespace deluge::adapters::io
