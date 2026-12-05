// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "arranger.hpp"
#include "parameter_scope.hpp"
#include "project.hpp"
#include "semantic_ui.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace deluge::adapters::ui {

// --- P012 Quick-Tap vs Hold Threshold & Modification Cancellation ---

struct TimedPadEvent final {
    PadCoord pad;
    bool pressed;
    std::uint64_t timestampMs;
    bool operator==(const TimedPadEvent&) const = default;
};

struct TimedClipViewState final {
    ClipGridViewState grid{};
    std::uint64_t quickTapThresholdMs{500}; // P012 default
    std::optional<std::uint64_t> headPressMs{};
    bool modifiedWhileHeld{false};
    bool liveRecording{false};
    std::uint32_t multiplyFactor{2};
    bool operator==(const TimedClipViewState&) const = default;
};

struct DeleteHeadTapAction final {
    core::NoteId noteId;
    bool operator==(const DeleteHeadTapAction&) const = default;
};

// --- Session, Arranger, Kit, and Tool Semantic Actions ---

struct LaunchSectionAction final {
    core::SectionId sectionId;
    core::AbsoluteTick launchTick;
    bool operator==(const LaunchSectionAction&) const = default;
};

struct ToggleTrackMuteAction final {
    core::TrackId trackId;
    bool muted;
    bool operator==(const ToggleTrackMuteAction&) const = default;
};

struct ToggleDrumRowMuteAction final {
    core::TrackId trackId;
    core::ClipId clipId;
    core::DrumRowId rowId;
    bool muted;
    bool operator==(const ToggleDrumRowMuteAction&) const = default;
};

struct PlaceArrangementRegionAction final {
    core::TrackId trackId;
    core::ClipId clipId;
    core::AbsoluteTick start;
    core::TickDuration length;
    bool operator==(const PlaceArrangementRegionAction&) const = default;
};

struct RemoveArrangementRegionAction final {
    core::RegionId regionId;
    bool operator==(const RemoveArrangementRegionAction&) const = default;
};

struct QueuePlaybackModeAction final {
    core::PlaybackDomainMode targetMode;
    core::AbsoluteTick boundaryTick;
    bool operator==(const QueuePlaybackModeAction&) const = default;
};

struct ToggleCrossScreenAction final {
    bool enabled;
    bool operator==(const ToggleCrossScreenAction&) const = default;
};

struct MultiplyClipAction final {
    std::uint32_t factor;
    bool operator==(const MultiplyClipAction&) const = default;
};

struct ToggleLiveRecordAction final {
    bool recording;
    bool operator==(const ToggleLiveRecordAction&) const = default;
};

struct EditParameterAction final {
    core::ParameterId parameterId;
    std::int32_t delta;
    bool operator==(const EditParameterAction&) const = default;
};

struct UndoAction final { bool operator==(const UndoAction&) const = default; };
struct RedoAction final { bool operator==(const RedoAction&) const = default; };

using ExtendedUiAction = std::variant<
    ToggleStepHeadAction,
    ShortenNoteTailAction,
    ExtendHeldNoteAction,
    AuditionPitchAction,
    DeleteHeadTapAction,
    LaunchSectionAction,
    ToggleTrackMuteAction,
    ToggleDrumRowMuteAction,
    PlaceArrangementRegionAction,
    RemoveArrangementRegionAction,
    QueuePlaybackModeAction,
    ToggleCrossScreenAction,
    MultiplyClipAction,
    ToggleLiveRecordAction,
    EditParameterAction,
    UndoAction,
    RedoAction>;

// P012 timed gesture handler: distinguishes quick head tap (deletes on release)
// from long hold (> quickTapThresholdMs) or modified selection (cancels delete).
std::vector<ExtendedUiAction> handleTimedClipPad(
    const core::Clip& clip,
    TimedClipViewState& view,
    TimedPadEvent ev);

// Marks currently held note as modified (length/velocity/condition changed),
// cancelling quick-tap deletion on release per P012.
void markHeldNoteModified(TimedClipViewState& view) noexcept;

// --- Session View (P013 view/mode independence, section launch, track mute) ---

enum class SessionPadRole : std::uint8_t {
    Empty = 0,
    ClipInactive = 1,
    ClipActive = 2,
    TrackUnmuted = 3,
    TrackMuted = 4
};

struct SessionViewState final {
    std::size_t trackScroll{0};
    core::PlaybackDomainMode playbackMode{core::PlaybackDomainMode::Session};
    bool transportRunning{false};
    std::optional<core::SectionId> activeSection{};
    core::AbsoluteTick nextLaunchBoundary{*core::AbsoluteTick::create(0)};
    bool operator==(const SessionViewState&) const = default;
};

struct SessionGridViewModel final {
    std::array<std::array<SessionPadRole, kGridCols>, kGridRows> cells{};
    bool operator==(const SessionGridViewModel&) const = default;
};

std::vector<ExtendedUiAction> handleSessionPad(
    const core::Project& project,
    const SessionViewState& view,
    const std::vector<core::TrackId>& mutedTracks,
    PadCoord pad,
    bool pressed);

SessionGridViewModel renderSessionGridView(
    const core::Project& project,
    const SessionViewState& view,
    const std::vector<core::TrackId>& mutedTracks);

OledDisplayModel renderSessionOled(
    const core::Project& project,
    const SessionViewState& view,
    std::size_t mutedTrackCount);

NumericDisplayModel renderSessionNumeric(const SessionViewState& view);

// --- Arranger View (timeline grid, region place/remove, P013 transitions) ---

enum class ArrangerPadRole : std::uint8_t {
    Empty = 0,
    RegionBody = 1,
    RegionStart = 2
};

struct ArrangerViewState final {
    std::size_t trackScroll{0};
    std::uint64_t scrollTicks{0};
    std::uint32_t ticksPerCol{24};
    core::PlaybackDomainMode playbackMode{core::PlaybackDomainMode::Arranger};
    bool transportRunning{false};
    bool operator==(const ArrangerViewState&) const = default;
};

struct ArrangerGridViewModel final {
    std::array<std::array<ArrangerPadRole, kGridCols>, kGridRows> cells{};
    std::optional<std::uint8_t> playheadCol{};
    bool operator==(const ArrangerGridViewModel&) const = default;
};

std::vector<ExtendedUiAction> handleArrangerPad(
    const core::Project& project,
    const core::Arrangement& arrangement,
    const ArrangerViewState& view,
    PadCoord pad,
    bool pressed);

ArrangerGridViewModel renderArrangerGridView(
    const core::Project& project,
    const core::Arrangement& arrangement,
    const ArrangerViewState& view,
    std::optional<core::AbsoluteTick> playhead = std::nullopt);

OledDisplayModel renderArrangerOled(
    const core::Arrangement& arrangement,
    const ArrangerViewState& view);

NumericDisplayModel renderArrangerNumeric(const ArrangerViewState& view);

// P013 encoder+PLAY mode switch request.
QueuePlaybackModeAction requestModeTransitionAction(
    core::PlaybackDomainMode targetMode,
    core::AbsoluteTick boundaryTick) noexcept;

// --- Tool & Kit Row Semantic Helpers ---

enum class ToolCommandKind : std::uint8_t {
    ToggleCrossScreen,
    MultiplyClip,
    ToggleLiveRecord,
    Undo,
    Redo
};

ExtendedUiAction handleToolCommand(TimedClipViewState& view, ToolCommandKind cmd);

ExtendedUiAction handleKitRowMutePad(
    core::TrackId trackId,
    core::ClipId clipId,
    core::DrumRowId rowId,
    bool currentlyMuted) noexcept;

OledDisplayModel renderToolOled(
    const TimedClipViewState& view,
    std::optional<core::ParameterId> activeParam = std::nullopt,
    std::optional<std::int32_t> activeParamValue = std::nullopt);

NumericDisplayModel renderToolNumeric(
    const TimedClipViewState& view,
    std::optional<core::ParameterId> activeParam = std::nullopt);

} // namespace deluge::adapters::ui
