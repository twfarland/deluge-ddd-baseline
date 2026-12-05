// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "project.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace deluge::core {

struct RegionIdTag;
using RegionId = CheckedValue<RegionIdTag, std::uint32_t, 1, UINT32_MAX>;

enum class ArrangementError {
    DuplicateRegionId,
    OverlappingRegion,
    UnknownTrackOrClip,
    InvalidWindow,
    TimeOverflow,
    TransitionInPast,
    PlaybackError
};

struct ArrangementRegion final {
    RegionId id;
    TrackId trackId;
    ClipId clipId;
    AbsoluteTick start;
    TickDuration length;
    bool operator==(const ArrangementRegion&) const = default;
};

// Validated non-overlapping per-track Arrangement timeline.
class Arrangement final {
public:
    static std::expected<Arrangement, ArrangementError> create(
        std::span<const ArrangementRegion> regions);

    std::span<const ArrangementRegion> regions() const & noexcept { return regions_; }
    std::span<const ArrangementRegion> regions() const && = delete;
    bool operator==(const Arrangement&) const = default;

private:
    explicit Arrangement(std::vector<ArrangementRegion> regions) : regions_(std::move(regions)) {}
    std::vector<ArrangementRegion> regions_;
};

// CORE-013: Exclusive playback mode vs independent UI view mode.
enum class PlaybackDomainMode : std::uint8_t { Session = 0, Arranger = 1 };
enum class UiViewMode : std::uint8_t { SessionView = 0, ArrangerView = 1, ClipView = 2 };

class TransportModeController final {
public:
    TransportModeController() noexcept = default;

    PlaybackDomainMode playbackMode() const noexcept { return playbackMode_; }
    UiViewMode uiView() const noexcept { return uiView_; }
    bool running() const noexcept { return running_; }
    std::optional<PlaybackDomainMode> pendingTransition() const noexcept { return pendingMode_; }
    std::optional<AbsoluteTick> pendingTransitionTick() const noexcept { return pendingTick_; }

    // Navigating UI view NEVER changes active playback mode while running (CORE-013).
    void navigateView(UiViewMode newView) noexcept;

    // Starting from stopped picks playback mode from current view (SessionView -> Session,
    // ArrangerView -> Arranger; ClipView keeps clip-entry context).
    void startTransport() noexcept;
    void stopTransport() noexcept;

    // Explicit scheduled Session <-> Arranger transition at `atTick`.
    std::expected<void, ArrangementError> scheduleTransition(
        PlaybackDomainMode target, AbsoluteTick atTick, AbsoluteTick currentCursor);

    // Commits a pending transition if `atTick >= pendingTransitionTick`.
    bool commitTransitionIfDue(AbsoluteTick atTick) noexcept;

private:
    PlaybackDomainMode playbackMode_{PlaybackDomainMode::Session};
    UiViewMode uiView_{UiViewMode::SessionView};
    bool running_{false};
    std::optional<PlaybackDomainMode> pendingMode_{};
    std::optional<AbsoluteTick> pendingTick_{};
};

// Deterministic Arranger timeline event scheduler over a Project and Arrangement.
// Schedules active regions in [begin, end), releasing sounding voices cleanly at each
// region's end boundary.
std::expected<std::vector<TrackTimedEvent>, ArrangementError> scheduleArrangementWindow(
    const Project& project,
    const Arrangement& arrangement,
    AbsoluteTick begin,
    AbsoluteTick end,
    std::span<const int> tickets = {});

} // namespace deluge::core
