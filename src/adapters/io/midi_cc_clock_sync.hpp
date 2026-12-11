// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "din_midi_stream.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace deluge::adapters::io {

// --- 1. Official 4.1.4 MIDI CC Learn Table (0 dynamic allocations) ---

enum class CcTargetParam : std::uint8_t {
    LpfCutoff = 0,
    LpfResonance = 1,
    HpfCutoff = 2,
    DelaySend = 3,
    ReverbSend = 4,
    SidechainSend = 5,
    Volume = 6
};

struct CcBinding final {
    bool active{false};
    std::uint8_t channel{0}; // 0..15 (0-based MIDI channel)
    std::uint8_t cc{0};      // 0..127
    std::uint8_t trackIndex{0};
    CcTargetParam param{CcTargetParam::LpfCutoff};
};

struct CcMappedAction final {
    std::uint8_t trackIndex{0};
    CcTargetParam param{CcTargetParam::LpfCutoff};
    float normalizedValue{0.0f}; // [0.0, 1.0]
};

class MidiCcLearnTable final {
public:
    static constexpr std::size_t kMaxBindings = 32;

    void armLearn(std::uint8_t trackIndex, CcTargetParam param) noexcept;
    void cancelLearn() noexcept { learning_ = false; }
    [[nodiscard]] bool isLearning() const noexcept { return learning_; }

    // Feeds an incoming MIDI CC (ch 0..15, cc 0..127, val 0..127).
    // If learning is armed, binds (ch, cc) -> armed target and disarms learn.
    std::optional<CcMappedAction> processCc(std::uint8_t channel, std::uint8_t cc, std::uint8_t value) noexcept;
    void clearAll() noexcept;
    [[nodiscard]] std::size_t bindingCount() const noexcept;

private:
    std::array<CcBinding, kMaxBindings> bindings_{};
    bool learning_{false};
    std::uint8_t armedTrack_{0};
    CcTargetParam armedParam_{CcTargetParam::LpfCutoff};
};

// --- 2. Official 4.1.4 External 24-PPQN MIDI Clock Follower (0 allocations) ---

struct ClockFollowerAction final {
    bool startTransport{false};
    bool stopTransport{false};
    std::optional<std::uint16_t> updatedBpm{};
};

class ExternalMidiClockFollower final {
public:
    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    [[nodiscard]] bool enabled() const noexcept { return enabled_; }
    void reset() noexcept;

    // Call with sample-frame timestamp whenever a realtime DIN/USB MIDI event arrives.
    ClockFollowerAction onRealtimeEvent(
        const DinMidiEvent& ev, std::uint64_t sampleFrame, std::uint32_t sampleRate = 44100u) noexcept;

private:
    bool enabled_{false};
    bool hasPrevPulse_{false};
    std::uint64_t prevPulseFrame_{0};
    std::array<std::uint64_t, 8> recentDeltas_{};
    std::size_t deltaCount_{0};
    std::size_t deltaCursor_{0};
};

// --- 3. Official 4.1.4 CV V/Oct Calibration & Gate Polarity ---

struct CvCalibrationProfile final {
    std::array<std::int16_t, 2> centsOffset{0, 0};     // [-1200, +1200]
    std::array<float, 2> voltsPerOctave{1.0f, 1.0f};   // [0.90, 1.10]
    std::uint8_t gateSTrigMask{0};                     // bit i = 1 -> S-Trig on Gate i

    [[nodiscard]] std::uint16_t midiPitchToDacCode(std::uint8_t cvChannel, std::int32_t midiPitch) const noexcept;
    [[nodiscard]] bool isGateSTrig(std::uint8_t gateIndex) const noexcept;
};

// --- 4. Pure USB-MIDI 1.0 4-Byte Event Packet Codec (CIN framing, 0 allocations) ---

// Encodes a parsed MIDI event into a standard USB-MIDI 1.0 32-bit little-endian Event Packet
// (byte0 = (cable<<4)|CIN, byte1 = status, byte2 = data1, byte3 = data2).
std::optional<std::uint32_t> encodeUsbMidiPacket(const DinMidiEvent& ev, std::uint8_t cable = 0u) noexcept;
std::optional<DinMidiEvent> decodeUsbMidiPacket(std::uint32_t packet) noexcept;

} // namespace deluge::adapters::io
