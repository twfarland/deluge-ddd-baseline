// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include "editing.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace deluge::core {

enum class MusicalToolError {
    InvalidParameter,
    NonAutomatableParameter,
    InvalidRegion,
    DuplicateNodePosition,
    PositionOutOfRange,
    InvalidEuclideanSpec,
    InvalidScaleRoot,
    InvalidArpConfig,
    TicketShortage,
    PitchOutOfRange,
    DomainValidationFailed
};

// ============================================================================
// CORE-005: Horizontal Clip Shift / Wrap
// ============================================================================

struct ClipShiftChangeSet final {
    Clip before;
    Clip after;
    std::int64_t stepTicks;
    bool operator==(const ClipShiftChangeSet&) const = default;
};

// Shifts all notes in `clip` by `stepTicks` (positive = right, negative = left),
// wrapping start positions modulo `clip.loopLength()` while preserving exact
// NoteIds, finite gate durations / SustainedLoop tails, velocities, and conditions.
std::expected<ClipShiftChangeSet, MusicalToolError> shiftClipHorizontal(
    const Clip& clip, std::int64_t stepTicks);

// ============================================================================
// CORE-010: Authored Automation Lanes & Reversible Region Edits
// ============================================================================

enum class AutomationParamId : std::uint16_t {
    LpfFreq = 1,
    LpfRes = 2,
    HpfFreq = 3,
    Volume = 4,
    Pan = 5,
    DelayAmount = 6,
    ReverbAmount = 7,
    PitchDetune = 8,
    Env1Attack = 9,
    Env1Release = 10,
    Osc1Volume = 11,
    Osc2Volume = 12,
    // Official 4.x (CORE-010): Stutter is explicitly NOT automatable.
    StutterRate = 100
};

constexpr bool isAutomatableParam(AutomationParamId param) noexcept {
    return param != AutomationParamId::StutterRate;
}

struct AutomationNode final {
    TickPosition position;
    std::int32_t value;
    bool interpolated{true};
    bool operator==(const AutomationNode&) const = default;
};

class AutomationLane final {
public:
    static std::expected<AutomationLane, MusicalToolError> create(
        AutomationParamId param,
        TickDuration loopLength,
        std::span<const AutomationNode> nodes);

    AutomationParamId param() const noexcept { return param_; }
    TickDuration loopLength() const noexcept { return loopLength_; }
    std::span<const AutomationNode> nodes() const & noexcept { return nodes_; }
    std::span<const AutomationNode> nodes() const && = delete;

    bool operator==(const AutomationLane&) const = default;

private:
    AutomationLane(AutomationParamId param, TickDuration loopLength, std::vector<AutomationNode> nodes)
        : param_(param), loopLength_(loopLength), nodes_(std::move(nodes)) {}

    AutomationParamId param_;
    TickDuration loopLength_;
    std::vector<AutomationNode> nodes_;
};

struct AutomationChangeSet final {
    AutomationLane before;
    AutomationLane after;
    bool operator==(const AutomationChangeSet&) const = default;
};

struct AutomationClipboard final {
    AutomationParamId param;
    TickDuration span;
    std::vector<AutomationNode> relativeNodes; // positions in [0, span)
    bool operator==(const AutomationClipboard&) const = default;
};

// Deletes nodes in half-open [begin, end) and returns a reversible change set.
std::expected<AutomationChangeSet, MusicalToolError> deleteAutomationRegion(
    const AutomationLane& lane, TickPosition begin, TickPosition end);

// Copies nodes in half-open [begin, end) with positions normalized relative to `begin`.
std::expected<AutomationClipboard, MusicalToolError> copyAutomationRegion(
    const AutomationLane& lane, TickPosition begin, TickPosition end);

// Pastes clipboard at `target`, replacing existing nodes in wrapped [target, target + span).
std::expected<AutomationChangeSet, MusicalToolError> pasteAutomationRegion(
    const AutomationLane& lane, const AutomationClipboard& clipboard, TickPosition target);

// Shifts all automation nodes horizontally by `stepTicks` modulo `lane.loopLength()`.
std::expected<AutomationChangeSet, MusicalToolError> shiftAutomationLane(
    const AutomationLane& lane, std::int64_t stepTicks);

// ============================================================================
// CORE-011: Euclidean Row Generator
// ============================================================================

struct EuclideanSpec final {
    std::uint32_t steps;
    std::uint32_t events;
    std::int32_t rotation{0};
    bool operator==(const EuclideanSpec&) const = default;
};

std::expected<std::vector<bool>, MusicalToolError> generateEuclideanPattern(EuclideanSpec spec);

std::expected<Clip, MusicalToolError> generateEuclideanRowClip(
    ClipId clipId,
    TickDuration stepTicks,
    EuclideanSpec spec,
    Pitch pitch,
    Velocity velocity,
    std::uint32_t firstNoteId = 1);

// ============================================================================
// Original Scales (Official 4.x)
// ============================================================================

enum class ScalePreset : std::uint8_t {
    Major = 0,
    Minor = 1,
    Dorian = 2,
    Phrygian = 3,
    Lydian = 4,
    Mixolydian = 5,
    Locrian = 6,
    PentatonicMinor = 7,
    PentatonicMajor = 8,
    Chromatic = 9
};

struct Scale final {
    std::uint8_t rootSemitone{0}; // 0 = C .. 11 = B
    ScalePreset preset{ScalePreset::Major};
    bool operator==(const Scale&) const = default;
};

std::span<const std::uint8_t> scaleIntervals(ScalePreset preset) noexcept;
std::expected<bool, MusicalToolError> isPitchInScale(Scale scale, Pitch pitch);
std::expected<Pitch, MusicalToolError> quantizePitchToScale(Scale scale, Pitch pitch);
std::expected<Pitch, MusicalToolError> scaleDegreeToPitch(
    Scale scale, std::int32_t octave, std::int32_t degree);

// ============================================================================
// Original Arpeggiator (Official 4.x)
// ============================================================================

enum class ArpMode : std::uint8_t {
    Off = 0,
    Up = 1,
    Down = 2,
    Both = 3,
    Random = 4
};

struct ArpConfig final {
    ArpMode mode{ArpMode::Up};
    std::uint8_t octaves{1}; // 1..4
    bool operator==(const ArpConfig&) const = default;
};

// Deterministic arpeggiator step sequence generator.
// `randomTickets` is consumed only when `config.mode == ArpMode::Random`.
std::expected<std::vector<Pitch>, MusicalToolError> generateArpSequence(
    ArpConfig config,
    std::span<const Pitch> heldPitches,
    std::size_t stepCount,
    std::span<const std::uint32_t> randomTickets = {});

} // namespace deluge::core
