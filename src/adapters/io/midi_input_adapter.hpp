// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "midi_cv_adapters.hpp"
#include "recording.hpp"
#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace deluge::adapters::io {

struct MidiInputNoteOn final {
    core::AbsoluteTick tick;
    core::Pitch pitch;
    core::Velocity velocity;
    std::uint8_t channel;
    bool operator==(const MidiInputNoteOn&) const = default;
};

struct MidiInputNoteOff final {
    core::AbsoluteTick tick;
    core::Pitch pitch;
    std::uint8_t channel;
    bool operator==(const MidiInputNoteOff&) const = default;
};

struct MidiInputMpeExpression final {
    core::AbsoluteTick tick;
    core::Pitch pitch;
    std::uint8_t memberChannel;
    std::int16_t pitchBend; // -8192..+8191 (0 = center)
    std::uint8_t pressure;  // 0..127
    std::uint8_t slideCc74; // 0..127
    bool operator==(const MidiInputMpeExpression&) const = default;
};

enum class MidiTransportCommandKind : std::uint8_t {
    Start = 0,
    Continue = 1,
    Stop = 2
};

struct MidiInputTransport final {
    core::AbsoluteTick tick;
    MidiTransportCommandKind command;
    bool operator==(const MidiInputTransport&) const = default;
};

struct MidiInputClockPulse final {
    core::AbsoluteTick tick;
    std::uint64_t pulseIndex;
    bool operator==(const MidiInputClockPulse&) const = default;
};

using MidiInputEvent = std::variant<
    MidiInputNoteOn,
    MidiInputNoteOff,
    MidiInputMpeExpression,
    MidiInputTransport,
    MidiInputClockPulse>;

enum class MidiInputError {
    InvalidMpeZone,
    InvalidMidiDataByte,
    InvalidClockRatio,
    ClockOverflow
};

// Deterministic MIDI / MPE input decoder (zero hardware UART/USB globals).
// - Normalizes NoteOn with velocity 0 to NoteOff per MIDI 1.0.
// - Tracks per-member-channel active notes and per-note bend/pressure/CC74 in MPE mode.
// - Decodes 24-PPQN MIDI Clock pulses and Start/Continue/Stop realtime bytes.
class MidiMpeInputAdapter final {
public:
    // std::nullopt = Omni (accepts all channels 1..16).
    static MidiMpeInputAdapter createStandard(std::optional<MidiChannel> listenChannel = std::nullopt);
    static std::expected<MidiMpeInputAdapter, MidiInputError> createMpe(MpeZoneConfig zone);

    std::expected<void, MidiInputError> consumeMessages(
        std::span<const TimedMidiMessage> messages,
        std::vector<MidiInputEvent>& out);

    std::uint64_t clockPulseCount() const noexcept { return clockPulses_; }
    void resetClockPulses() noexcept { clockPulses_ = 0; }

private:
    struct MemberState final {
        std::optional<core::Pitch> activePitch{};
        std::int16_t pitchBend{0};
        std::uint8_t pressure{0};
        std::uint8_t slideCc74{64};
    };

    explicit MidiMpeInputAdapter(std::optional<MidiChannel> listenChannel) noexcept
        : mpeEnabled_(false), listenChannel_(listenChannel) {}
    explicit MidiMpeInputAdapter(MpeZoneConfig zone) noexcept
        : mpeEnabled_(true), mpeZone_(zone) {}

    bool isMemberChannel(std::uint8_t ch) const noexcept;

    bool mpeEnabled_{false};
    std::optional<MidiChannel> listenChannel_{};
    std::optional<MpeZoneConfig> mpeZone_{};
    std::array<MemberState, 17> memberStates_{}; // indexed 1..16
    std::uint64_t clockPulses_{0};
};

// Exact integer 24-PPQN external MIDI clock -> musical tick synchronizer (zero float drift).
// Tick for pulse p: origin + floor(p * targetTpqn * numerator / (24 * denominator)).
class ExternalClockSync final {
public:
    static std::expected<ExternalClockSync, MidiInputError> create(
        core::TicksPerQuarter targetTpqn,
        core::AbsoluteTick origin,
        std::uint32_t numerator = 1,
        std::uint32_t denominator = 1);

    std::expected<core::AbsoluteTick, MidiInputError> tickForPulse(std::uint64_t pulseIndex) const noexcept;
    std::expected<core::AbsoluteTick, MidiInputError> advancePulse() noexcept;
    void reset(core::AbsoluteTick newOrigin) noexcept;

    std::uint64_t pulseCount() const noexcept { return pulseCount_; }
    core::AbsoluteTick origin() const noexcept { return origin_; }
    core::TicksPerQuarter targetTpqn() const noexcept { return tpqn_; }

private:
    ExternalClockSync(core::TicksPerQuarter tpqn, core::AbsoluteTick origin,
                      std::uint64_t num, std::uint64_t den) noexcept
        : tpqn_(tpqn), origin_(origin), num_(num), den_(den) {}

    core::TicksPerQuarter tpqn_;
    core::AbsoluteTick origin_;
    std::uint64_t num_; // targetTpqn * numerator
    std::uint64_t den_; // 24 * denominator
    std::uint64_t pulseCount_{0};
};

// Bridges decoded MidiInputEvents into a core::LiveRecorder:
// NoteOn -> recordNoteOn, NoteOff -> recordNoteOff, Transport Stop -> flushHeldNotes.
// Expression and ClockPulse events are ignored by the note recorder.
std::expected<std::size_t, core::RecordingError> feedMidiInputToLiveRecorder(
    std::span<const MidiInputEvent> events,
    core::LiveRecorder& recorder);

} // namespace deluge::adapters::io
