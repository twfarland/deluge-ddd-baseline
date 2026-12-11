// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>

namespace deluge::adapters::io {

enum class DinMidiEventKind : std::uint8_t {
    NoteOn = 0,
    NoteOff = 1,
    ClockPulse = 2,
    Start = 3,
    Continue = 4,
    Stop = 5,
    ControlChange = 6
};

struct DinMidiEvent final {
    DinMidiEventKind kind{DinMidiEventKind::ClockPulse};
    std::uint8_t channel{0};  // 0..15
    std::uint8_t data1{0};    // MIDI note 0..127
    std::uint8_t data2{0};    // velocity 0..127
    bool operator==(const DinMidiEvent&) const = default;
};

// Pure, zero-allocation 5-pin DIN MIDI 1.0 UART byte-stream parser.
// Supports running status, Note On (velocity 0 -> Note Off), Note Off, and
// interleaved System Real-Time messages (0xF8 Clock, 0xFA Start, 0xFB Continue, 0xFC Stop).
class DinMidiByteParser final {
public:
    void reset() noexcept;
    std::optional<DinMidiEvent> feed(std::uint8_t byte) noexcept;

private:
    static std::uint8_t expectedDataBytes(std::uint8_t status) noexcept;

    std::uint8_t runningStatus_{0};
    std::uint8_t data0_{0};
    std::uint8_t dataCount_{0};
    bool inSysEx_{false};
};

} // namespace deluge::adapters::io
