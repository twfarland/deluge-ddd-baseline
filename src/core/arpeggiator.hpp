// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include "performance.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace deluge::core {

// Official Deluge 4.1.4 Arpeggiator modes (Guidebook Ch. 4).
enum class ArpMode : std::uint8_t {
    Off = 0,
    Up,
    Down,
    Both,
    Random
};

struct ArpConfig final {
    ArpMode mode{ArpMode::Off};
    std::uint8_t numOctaves{1};     // 1..4
    std::uint32_t rateTicks{6};     // ticks per arp step (e.g. 6 = 16th note at 24 PPQN)
    float gateNormalized{0.50f};    // 0.05..0.98 fraction of rateTicks

    bool operator==(const ArpConfig&) const = default;
};

// Fixed-capacity, zero-allocation real-time Official 4.1.4 Arpeggiator.
// Consumes held note-on/off inputs and deterministically emits TimedEvents with
// strictly unique monotonic ActivationIds and guaranteed Off on release/stop.
class RtArpeggiator final {
public:
    static constexpr std::size_t kMaxHeldNotes = 16;

    void setConfig(ArpConfig cfg) noexcept;
    [[nodiscard]] const ArpConfig& config() const noexcept { return config_; }
    [[nodiscard]] std::size_t heldCount() const noexcept { return heldCount_; }
    [[nodiscard]] bool hasSoundingNote() const noexcept { return soundingActive_; }

    // Feeds a held input key (e.g. pad/MIDI/sequencer gate) into the arp note pool.
    void noteOn(std::uint8_t pitch, std::uint8_t velocity, AbsoluteTick nowTick) noexcept;
    void noteOff(std::uint8_t pitch, AbsoluteTick nowTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept;

    // Steps the arpeggiator across [beginTick, endTick) using an explicit deterministic ticket (0..19).
    void stepInto(
        AbsoluteTick beginTick,
        AbsoluteTick endTick,
        int randomTicket,
        std::span<TimedEvent> out,
        std::size_t& outCount) noexcept;

    // Immediately releases any currently sounding arp note and clears held pool (0 allocs).
    void stopInto(AbsoluteTick atTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept;

private:
    struct HeldNote final {
        std::uint8_t pitch{60};
        std::uint8_t velocity{100};
    };

    void emitSoundingOff(AbsoluteTick atTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept;
    void pickNextStep(int randomTicket, std::uint8_t& outPitch, std::uint8_t& outVel) noexcept;

    ArpConfig config_{};
    std::array<HeldNote, kMaxHeldNotes> held_{};
    std::size_t heldCount_{0};

    std::size_t stepIndex_{0};
    bool directionUp_{true};
    bool phaseArmed_{false};
    std::uint64_t nextStepTick_{0};

    bool soundingActive_{false};
    std::uint8_t soundingPitch_{60};
    std::uint8_t soundingVel_{100};
    std::uint64_t soundingReleaseTick_{0};
    EventIdentity soundingId_{
        *ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)};
    std::uint64_t nextActivation_{0x60000000ULL};
};

} // namespace deluge::core
