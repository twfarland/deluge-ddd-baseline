// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include "editing.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace deluge::adapters::ui {

constexpr std::uint8_t kGridCols = 16;
constexpr std::uint8_t kGridRows = 8;

struct PadCoord final {
    std::uint8_t col; // 0..15
    std::uint8_t row; // 0..7
    bool operator==(const PadCoord&) const = default;
};

// Display/selection/zoom state lives strictly in the UI adapter, NEVER in Composition.
struct ClipGridViewState final {
    std::uint32_t scrollTicks{0};
    std::uint32_t ticksPerCol{6}; // 1/16th step at 24 TPQN
    std::int32_t basePitch{60};   // row 0 MIDI pitch
    bool transportRunning{false};
    bool crossScreenEnabled{false};
    std::optional<PadCoord> heldHeadPad{};
    std::optional<core::NoteId> selectedNote{};
    std::optional<core::Pitch> activeStepAudition{};
    bool operator==(const ClipGridViewState&) const = default;
};

// Semantic UI commands emitted by the gesture interpreter.
struct ToggleStepHeadAction final {
    core::TickPosition onset;
    core::Pitch pitch;
    core::TickDuration defaultDuration;
    bool operator==(const ToggleStepHeadAction&) const = default;
};

struct ShortenNoteTailAction final {
    core::NoteId noteId;
    core::TickDuration newDuration;
    bool operator==(const ShortenNoteTailAction&) const = default;
};

struct ExtendHeldNoteAction final {
    core::NoteId noteId;
    core::TickDuration newDuration;
    bool operator==(const ExtendHeldNoteAction&) const = default;
};

struct AuditionPitchAction final {
    core::Pitch pitch;
    core::Velocity velocity;
    bool on;
    bool operator==(const AuditionPitchAction&) const = default;
};

using UiAction = std::variant<
    ToggleStepHeadAction,
    ShortenNoteTailAction,
    ExtendHeldNoteAction,
    AuditionPitchAction>;

// Interprets grid pad press/release into semantic commands + CORE-012 audition rules.
class SemanticGestureInterpreter final {
public:
    static std::vector<UiAction> handleGridPad(
        const core::Clip& clip,
        ClipGridViewState& view,
        PadCoord pad,
        bool pressed);

    // Dedicated audition column works in BOTH stopped and running transport (CORE-012).
    static std::vector<UiAction> handleAuditionPad(
        const ClipGridViewState& view,
        std::uint8_t row,
        bool pressed);
};

// Semantic 16x8 Pad/LED view model.
enum class PadVisualRole : std::uint8_t {
    Empty = 0,
    NoteHead = 1,
    NoteTail = 2,
    SustainedDrone = 3
};

struct PadGridViewModel final {
    std::array<std::array<PadVisualRole, kGridCols>, kGridRows> cells{};
    std::optional<std::uint8_t> playheadCol{};
    bool operator==(const PadGridViewModel&) const = default;
};

PadGridViewModel renderClipGridView(
    const core::Clip& clip,
    const ClipGridViewState& view,
    std::optional<core::TickPosition> playhead = std::nullopt);

// OLED (Official 4.1) semantic display view model.
struct OledDisplayModel final {
    std::string title;
    std::string detail;
    std::string statusTag;
    bool operator==(const OledDisplayModel&) const = default;
};

// Classic 4-character 7-segment Numeric (Official 4.0) semantic display view model.
struct NumericDisplayModel final {
    std::array<char, 4> chars{' ', ' ', ' ', ' '};
    std::array<bool, 4> dots{false, false, false, false};
    bool operator==(const NumericDisplayModel&) const = default;
};

OledDisplayModel renderOledDisplay(const core::Clip& clip, const ClipGridViewState& view);
NumericDisplayModel renderNumericDisplay(const core::Clip& clip, const ClipGridViewState& view);

} // namespace deluge::adapters::ui
