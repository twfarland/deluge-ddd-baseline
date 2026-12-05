// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "project.hpp"
#include "sample_clock.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace deluge::adapters::io {

enum class IoAdapterError {
    InvalidChannel,
    InvalidMpeZone,
    PitchOutOfMidiRange,
    MemberChannelExhausted,
    DuplicateVoiceIdentity,
    UnknownVoiceIdentity,
    InvalidCalibration,
    InvalidWindow
};

struct MidiChannelTag;
using MidiChannel = core::CheckedValue<MidiChannelTag, std::uint8_t, 1, 16>;

enum class MidiMessageKind : std::uint8_t {
    NoteOn = 0x90,
    NoteOff = 0x80,
    PitchBend = 0xE0,
    ChannelPressure = 0xD0,
    ControlChange = 0xB0,
    ClockPulse = 0xF8,
    Start = 0xFA,
    Continue = 0xFB,
    Stop = 0xFC
};

struct TimedMidiMessage final {
    core::AbsoluteTick tick;
    MidiMessageKind kind;
    std::uint8_t channel; // 1..16 for channel messages, 0 for system realtime
    std::uint8_t data1;
    std::uint8_t data2;
    bool operator==(const TimedMidiMessage&) const = default;
};

struct MpeZoneConfig final {
    MidiChannel masterChannel;
    MidiChannel firstMemberChannel;
    MidiChannel lastMemberChannel;
    bool operator==(const MpeZoneConfig&) const = default;
};

// Deterministic MIDI / MPE event adapter consuming core TrackTimedEvents without hardware globals.
class MidiMpeAdapter final {
public:
    static std::expected<MidiMpeAdapter, IoAdapterError> createStandard(MidiChannel channel);
    static std::expected<MidiMpeAdapter, IoAdapterError> createMpe(MpeZoneConfig zone);

    // Consumes scheduled TrackTimedEvents into `out` deterministically.
    std::expected<void, IoAdapterError> consumeEvents(
        std::span<const core::TrackTimedEvent> events,
        std::vector<TimedMidiMessage>& out);

    // Emits deterministic 24-PPQN MIDI Clock pulses (0xF8) in half-open [begin, end).
    static std::expected<void, IoAdapterError> emitClockPulses(
        core::AbsoluteTick begin,
        core::AbsoluteTick end,
        core::TicksPerQuarter ticksPerQuarter,
        std::vector<TimedMidiMessage>& out);

    std::size_t activeMpeVoiceCount() const noexcept { return activeVoices_.size(); }

private:
    struct ActiveMpeVoice final {
        core::EventIdentity identity;
        std::uint8_t memberChannel;
    };

    explicit MidiMpeAdapter(std::uint8_t fixedChannel) noexcept
        : mpeEnabled_(false), fixedChannel_(fixedChannel) {}
    explicit MidiMpeAdapter(MpeZoneConfig zone) noexcept
        : mpeEnabled_(true), fixedChannel_(zone.masterChannel.value()), mpeZone_(zone),
          nextMemberChannel_(zone.firstMemberChannel.value()) {}

    bool mpeEnabled_;
    std::uint8_t fixedChannel_;
    std::optional<MpeZoneConfig> mpeZone_{};
    std::uint8_t nextMemberChannel_{2};
    std::vector<ActiveMpeVoice> activeVoices_;
};

// Deterministic 1V/Oct CV + Gate + Analog Clock adapter (zero hardware DAC/timer globals).
struct CvCalibration final {
    std::int32_t millivoltsPerOctave{1000}; // 1000 mV = 1.0 V/Oct
    std::int32_t zeroVoltMidiPitch{24};    // C1 = 0 V
    std::int32_t minMillivolts{0};
    std::int32_t maxMillivolts{10000};
    bool operator==(const CvCalibration&) const = default;
};

struct CvGateEvent final {
    core::AbsoluteTick tick;
    std::uint8_t channel; // 1..2 (CV/Gate pair)
    bool gateHigh;
    std::int32_t pitchMillivolts;
    bool operator==(const CvGateEvent&) const = default;
};

class CvGateAdapter final {
public:
    static std::expected<CvGateAdapter, IoAdapterError> create(
        std::uint8_t channel, CvCalibration calibration);

    std::expected<void, IoAdapterError> consumeEvents(
        std::span<const core::TrackTimedEvent> events,
        std::vector<CvGateEvent>& out);

    std::int32_t pitchToMillivolts(core::Pitch pitch) const noexcept;

private:
    CvGateAdapter(std::uint8_t channel, CvCalibration calibration) noexcept
        : channel_(channel), calibration_(calibration) {}

    struct HeldNote final {
        core::EventIdentity identity;
        core::Pitch pitch;
    };

    std::uint8_t channel_;
    CvCalibration calibration_;
    std::vector<HeldNote> heldStack_; // Monophonic last-note priority stack
};

} // namespace deluge::adapters::io
