// SPDX-License-Identifier: GPL-3.0-or-later
#include "arranger.hpp"

#include <algorithm>
#include <limits>
#include <vector>

namespace deluge::core {

std::expected<Arrangement, ArrangementError> Arrangement::create(
    std::span<const ArrangementRegion> regions) {
    std::vector<ArrangementRegion> sorted(regions.begin(), regions.end());

    // Check overflow and duplicate IDs.
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        if (sorted[i].length.value() > UINT64_MAX - sorted[i].start.value()) {
            return std::unexpected(ArrangementError::TimeOverflow);
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (sorted[i].id == sorted[j].id) {
                return std::unexpected(ArrangementError::DuplicateRegionId);
            }
        }
    }

    std::sort(sorted.begin(), sorted.end(), [](const ArrangementRegion& a, const ArrangementRegion& b) {
        if (a.trackId.value() != b.trackId.value()) {
            return a.trackId.value() < b.trackId.value();
        }
        if (a.start.value() != b.start.value()) {
            return a.start.value() < b.start.value();
        }
        return a.id.value() < b.id.value();
    });

    // Enforce non-overlapping regions per track.
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i].trackId == sorted[i - 1].trackId) {
            const std::uint64_t prevEnd = sorted[i - 1].start.value() + sorted[i - 1].length.value();
            if (sorted[i].start.value() < prevEnd) {
                return std::unexpected(ArrangementError::OverlappingRegion);
            }
        }
    }

    return Arrangement(std::move(sorted));
}

void TransportModeController::navigateView(UiViewMode newView) noexcept {
    uiView_ = newView;
}

void TransportModeController::startTransport() noexcept {
    if (!running_) {
        if (uiView_ == UiViewMode::ArrangerView) {
            playbackMode_ = PlaybackDomainMode::Arranger;
        } else if (uiView_ == UiViewMode::SessionView) {
            playbackMode_ = PlaybackDomainMode::Session;
        }
        // ClipView preserves existing playbackMode_ (clip-entry context).
        running_ = true;
    }
}

void TransportModeController::stopTransport() noexcept {
    running_ = false;
    pendingMode_.reset();
    pendingTick_.reset();
}

std::expected<void, ArrangementError> TransportModeController::scheduleTransition(
    PlaybackDomainMode target, AbsoluteTick atTick, AbsoluteTick currentCursor) {
    if (atTick.value() < currentCursor.value()) {
        return std::unexpected(ArrangementError::TransitionInPast);
    }
    pendingMode_ = target;
    pendingTick_ = atTick;
    return {};
}

bool TransportModeController::commitTransitionIfDue(AbsoluteTick atTick) noexcept {
    if (pendingMode_.has_value() && pendingTick_.has_value() && atTick.value() >= pendingTick_->value()) {
        playbackMode_ = *pendingMode_;
        pendingMode_.reset();
        pendingTick_.reset();
        return true;
    }
    return false;
}

namespace {

const ClipDefinition* findClipDefinition(const Project& project, TrackId trackId, ClipId clipId) noexcept {
    for (const auto& track : project.tracks()) {
        if (track.id() != trackId) {
            continue;
        }
        for (const auto& clipAlt : track.clips()) {
            if (const auto* sc = std::get_if<SynthClip>(&clipAlt)) {
                if (sc->clip.id() == clipId) {
                    return &clipAlt;
                }
            } else if (const auto* kc = std::get_if<KitClip>(&clipAlt)) {
                if (kc->id() == clipId) {
                    return &clipAlt;
                }
            }
        }
    }
    return nullptr;
}

std::expected<void, ArrangementError> scheduleSingleClipInRegion(
    const Clip& clip,
    const ArrangementRegion& region,
    std::optional<DrumRowId> drumRow,
    AbsoluteTick begin,
    AbsoluteTick end,
    std::span<const int> tickets,
    std::size_t& ticketOffset,
    std::vector<TrackTimedEvent>& out) {
    const std::uint64_t regStart = region.start.value();
    const std::uint64_t regEnd = regStart + region.length.value();

    // Skip regions completely outside [begin, end) (except release right at regEnd if begin <= regEnd < end).
    if (begin == end || regEnd < begin.value() || regStart >= end.value()) {
        return {};
    }

    const std::uint64_t activeEnd = std::min(end.value(), regEnd);
    auto activation = ActivationId::create(region.id.value());
    if (!activation) {
        return std::unexpected(ArrangementError::PlaybackError);
    }
    auto player = ClipPlayer::activate(clip, *activation, region.start);
    if (!player) {
        return std::unexpected(ArrangementError::PlaybackError);
    }

    // Advance from region.start to activeEnd (we emit only events in [begin, end)).
    auto sched = player->schedule(
        region.start,
        AbsoluteTick::create(activeEnd).value(),
        tickets.subspan(std::min(ticketOffset, tickets.size())));
    if (!sched) {
        return std::unexpected(ArrangementError::PlaybackError);
    }
    ticketOffset += sched->ticketsConsumed;

    for (const auto& ev : sched->events) {
        if (ev.tick.value() >= begin.value() && ev.tick.value() < end.value()) {
            out.push_back(TrackTimedEvent{region.trackId, region.clipId, drumRow, ev});
        }
    }

    // If region ends inside [begin, end), emit explicit release Offs at regEnd.
    if (regEnd >= begin.value() && regEnd < end.value()) {
        auto stopTick = AbsoluteTick::create(regEnd).value();
        auto stopped = player->stop(stopTick);
        if (!stopped) {
            return std::unexpected(ArrangementError::PlaybackError);
        }
        for (const auto& ev : *stopped) {
            out.push_back(TrackTimedEvent{region.trackId, region.clipId, drumRow, ev});
        }
    }
    return {};
}

} // namespace

std::expected<std::vector<TrackTimedEvent>, ArrangementError> scheduleArrangementWindow(
    const Project& project,
    const Arrangement& arrangement,
    AbsoluteTick begin,
    AbsoluteTick end,
    std::span<const int> tickets) {
    if (end.value() < begin.value()) {
        return std::unexpected(ArrangementError::InvalidWindow);
    }

    std::vector<TrackTimedEvent> out;
    std::size_t ticketOffset = 0;

    for (const auto& region : arrangement.regions()) {
        const ClipDefinition* clipDef = findClipDefinition(project, region.trackId, region.clipId);
        if (clipDef == nullptr) {
            return std::unexpected(ArrangementError::UnknownTrackOrClip);
        }

        if (const auto* sc = std::get_if<SynthClip>(clipDef)) {
            auto r = scheduleSingleClipInRegion(
                sc->clip, region, std::nullopt, begin, end, tickets, ticketOffset, out);
            if (!r) {
                return std::unexpected(r.error());
            }
        } else if (const auto* kc = std::get_if<KitClip>(clipDef)) {
            for (const auto& row : kc->rows()) {
                auto rowClip = Clip::create(kc->id(), row.loopLength(), row.notes());
                if (!rowClip) {
                    return std::unexpected(ArrangementError::PlaybackError);
                }
                auto r = scheduleSingleClipInRegion(
                    *rowClip, region, row.id(), begin, end, tickets, ticketOffset, out);
                if (!r) {
                    return std::unexpected(r.error());
                }
            }
        }
    }

    std::stable_sort(out.begin(), out.end(), [](const TrackTimedEvent& a, const TrackTimedEvent& b) {
        if (a.event.tick.value() != b.event.tick.value()) {
            return a.event.tick.value() < b.event.tick.value();
        }
        if (a.event.kind != b.event.kind) {
            return a.event.kind == EventKind::Off; // Releases before onsets at equal ticks.
        }
        if (a.track.value() != b.track.value()) {
            return a.track.value() < b.track.value();
        }
        if (a.clip.value() != b.clip.value()) {
            return a.clip.value() < b.clip.value();
        }
        const std::uint32_t rowA = a.drumRow.has_value() ? a.drumRow->value() : 0U;
        const std::uint32_t rowB = b.drumRow.has_value() ? b.drumRow->value() : 0U;
        if (rowA != rowB) {
            return rowA < rowB;
        }
        if (a.event.identity.activation.value() != b.event.identity.activation.value()) {
            return a.event.identity.activation.value() < b.event.identity.activation.value();
        }
        if (a.event.identity.note.value() != b.event.identity.note.value()) {
            return a.event.identity.note.value() < b.event.identity.note.value();
        }
        return a.event.identity.onset.value() < b.event.identity.onset.value();
    });

    return out;
}

} // namespace deluge::core
