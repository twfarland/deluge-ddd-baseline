// SPDX-License-Identifier: GPL-3.0-or-later
#include "semantic_ui_flows.hpp"
#include <algorithm>
#include <limits>

namespace deluge::adapters::ui {
namespace {

bool isTrackMutedInList(const std::vector<core::TrackId>& muted, core::TrackId id) noexcept {
    for (const auto m : muted) {
        if (m == id) return true;
    }
    return false;
}

bool clipInSection(const core::Project& project, core::SectionId secId, core::ClipId clipId) noexcept {
    for (const auto& sec : project.sections()) {
        if (sec.id() == secId) {
            for (const auto cid : sec.clipIds()) {
                if (cid == clipId) return true;
            }
            break;
        }
    }
    return false;
}

std::optional<std::pair<const core::Note*, bool>> findNoteAtTick(
    const core::Clip& clip, std::int32_t pitchVal, std::uint32_t tickVal) noexcept {
    const std::uint64_t loopLen = clip.loopLength().value();
    if (tickVal >= loopLen) return std::nullopt;
    for (const auto& note : clip.notes()) {
        if (note.pitch().value() != pitchVal) continue;
        const std::uint64_t onset = note.onset().value();
        if (onset == tickVal) return std::pair{&note, true};
        const auto art = note.articulation();
        if (std::holds_alternative<core::SustainedLoop>(art)) {
            return std::pair{&note, false};
        }
        const auto* fg = std::get_if<core::FiniteGate>(&art);
        if (!fg) continue;
        const std::uint64_t end = onset + fg->duration.value();
        if (end <= loopLen) {
            if (tickVal > onset && tickVal < end) return std::pair{&note, false};
        } else {
            const std::uint64_t wrappedEnd = end - loopLen;
            if (tickVal > onset || tickVal < wrappedEnd) return std::pair{&note, false};
        }
    }
    return std::nullopt;
}

std::optional<std::uint32_t> colToTickSafe(const ClipGridViewState& view, std::uint8_t col) noexcept {
    if (view.ticksPerCol == 0) return std::nullopt;
    const std::uint64_t t =
        static_cast<std::uint64_t>(view.scrollTicks) +
        static_cast<std::uint64_t>(col) * static_cast<std::uint64_t>(view.ticksPerCol);
    if (t > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
    return static_cast<std::uint32_t>(t);
}

std::optional<std::int32_t> rowToPitchSafe(const ClipGridViewState& view, std::uint8_t row) noexcept {
    const std::int64_t p = static_cast<std::int64_t>(view.basePitch) + static_cast<std::int64_t>(row);
    if (p < std::numeric_limits<std::int32_t>::min() || p > std::numeric_limits<std::int32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(p);
}

} // namespace

void markHeldNoteModified(TimedClipViewState& view) noexcept {
    if (view.grid.heldHeadPad.has_value()) {
        view.modifiedWhileHeld = true;
    }
}

std::vector<ExtendedUiAction> handleTimedClipPad(
    const core::Clip& clip,
    TimedClipViewState& view,
    TimedPadEvent ev) {
    std::vector<ExtendedUiAction> actions;
    if (ev.pad.col >= kGridCols || ev.pad.row >= kGridRows || view.grid.ticksPerCol == 0) {
        return actions;
    }

    const auto tickOpt = colToTickSafe(view.grid, ev.pad.col);
    const auto pitchOpt = rowToPitchSafe(view.grid, ev.pad.row);
    if (!tickOpt || !pitchOpt) return actions;
    const std::uint32_t targetTick = *tickOpt;
    const std::int32_t targetPitch = *pitchOpt;

    if (!ev.pressed) {
        // Release: always stop any active step audition (even if transport started while held).
        if (view.grid.activeStepAudition.has_value()) {
            actions.push_back(AuditionPitchAction{*view.grid.activeStepAudition, *core::Velocity::create(100), false});
            view.grid.activeStepAudition.reset();
        }
        if (view.grid.heldHeadPad == ev.pad) {
            if (view.grid.selectedNote.has_value() && view.headPressMs.has_value() && !view.modifiedWhileHeld) {
                if (ev.timestampMs >= *view.headPressMs &&
                    (ev.timestampMs - *view.headPressMs) <= view.quickTapThresholdMs) {
                    actions.push_back(DeleteHeadTapAction{*view.grid.selectedNote});
                }
            }
            view.grid.heldHeadPad.reset();
            view.grid.selectedNote.reset();
            view.headPressMs.reset();
            view.modifiedWhileHeld = false;
        }
        return actions;
    }

    if (targetTick >= clip.loopLength().value()) {
        return actions;
    }

    // Check held-head extension gesture (same row, pad strictly to the right of held head).
    if (view.grid.heldHeadPad.has_value() && view.grid.selectedNote.has_value() &&
        view.grid.heldHeadPad->row == ev.pad.row && ev.pad.col > view.grid.heldHeadPad->col) {
        for (const auto& note : clip.notes()) {
            if (note.id() == *view.grid.selectedNote && note.pitch().value() == targetPitch &&
                targetTick > note.onset().value()) {
                const std::uint64_t newDur64 =
                    static_cast<std::uint64_t>(targetTick - note.onset().value()) +
                    static_cast<std::uint64_t>(view.grid.ticksPerCol);
                const std::uint64_t clamped = std::min<std::uint64_t>(newDur64, clip.loopLength().value());
                if (auto dur = core::TickDuration::create(clamped)) {
                    actions.push_back(ExtendHeldNoteAction{note.id(), *dur});
                    view.modifiedWhileHeld = true; // Cancels quick-tap delete on release (P012).
                    return actions;
                }
            }
        }
    }

    const auto hit = findNoteAtTick(clip, targetPitch, targetTick);
    if (!hit) {
        // Empty pad -> enter note immediately and audition only while stopped.
        auto pos = core::TickPosition::create(targetTick);
        auto p = core::Pitch::create(targetPitch);
        auto d = core::TickDuration::create(std::min<std::uint32_t>(view.grid.ticksPerCol, clip.loopLength().value()));
        if (pos && p && d) {
            actions.push_back(ToggleStepHeadAction{*pos, *p, *d});
            if (!view.grid.transportRunning) {
                actions.push_back(AuditionPitchAction{*p, *core::Velocity::create(100), true});
                view.grid.activeStepAudition = *p;
            }
        }
        return actions;
    }

    const core::Note* note = hit->first;
    const bool isHead = hit->second;
    if (isHead) {
        // Select head on press; quick release deletes unless held > threshold or modified (P012).
        view.grid.heldHeadPad = ev.pad;
        view.grid.selectedNote = note->id();
        view.headPressMs = ev.timestampMs;
        view.modifiedWhileHeld = false;
        if (!view.grid.transportRunning) {
            actions.push_back(AuditionPitchAction{note->pitch(), note->velocity(), true});
            view.grid.activeStepAudition = note->pitch();
        }
    } else {
        // Tail tap shortens note to tail start (never creates a new onset, CORE-003/P012).
        const std::uint64_t loopLen = clip.loopLength().value();
        const std::uint64_t onset = note->onset().value();
        const std::uint64_t dist = (targetTick >= onset)
                                       ? (targetTick - onset)
                                       : ((loopLen - onset) + targetTick);
        if (dist >= 1) {
            if (auto newDur = core::TickDuration::create(dist)) {
                actions.push_back(ShortenNoteTailAction{note->id(), *newDur});
            }
        }
    }
    return actions;
}

std::vector<ExtendedUiAction> handleSessionPad(
    const core::Project& project,
    const SessionViewState& view,
    const std::vector<core::TrackId>& mutedTracks,
    PadCoord pad,
    bool pressed) {
    std::vector<ExtendedUiAction> actions;
    if (!pressed || pad.col >= kGridCols || pad.row >= kGridRows) return actions;

    const std::size_t trackIdx = view.trackScroll + pad.row;
    if (trackIdx >= project.tracks().size()) return actions;
    const auto& track = project.tracks()[trackIdx];

    if (pad.col == kGridCols - 1) {
        const bool nowMuted = !isTrackMutedInList(mutedTracks, track.id());
        actions.push_back(ToggleTrackMuteAction{track.id(), nowMuted});
        return actions;
    }

    if (pad.col < 12) {
        auto secId = core::SectionId::create(pad.col);
        if (!secId) return actions;
        for (const auto& sec : project.sections()) {
            if (sec.id() == *secId) {
                actions.push_back(LaunchSectionAction{*secId, view.nextLaunchBoundary});
                break;
            }
        }
    }
    return actions;
}

SessionGridViewModel renderSessionGridView(
    const core::Project& project,
    const SessionViewState& view,
    const std::vector<core::TrackId>& mutedTracks) {
    SessionGridViewModel vm{};
    for (std::uint8_t row = 0; row < kGridRows; ++row) {
        const std::size_t trackIdx = view.trackScroll + row;
        if (trackIdx >= project.tracks().size()) continue;
        const auto& track = project.tracks()[trackIdx];
        const bool muted = isTrackMutedInList(mutedTracks, track.id());
        vm.cells[row][kGridCols - 1] = muted ? SessionPadRole::TrackMuted : SessionPadRole::TrackUnmuted;

        for (std::uint8_t col = 0; col < 12; ++col) {
            auto secId = core::SectionId::create(col);
            if (!secId) continue;
            bool hasClip = false;
            for (const auto& cd : track.clips()) {
                if (clipInSection(project, *secId, core::clipIdOf(cd))) {
                    hasClip = true;
                    break;
                }
            }
            if (hasClip) {
                const bool active = view.activeSection.has_value() && *view.activeSection == *secId;
                vm.cells[row][col] = active ? SessionPadRole::ClipActive : SessionPadRole::ClipInactive;
            }
        }
    }
    return vm;
}

OledDisplayModel renderSessionOled(
    const core::Project& project,
    const SessionViewState& view,
    std::size_t mutedTrackCount) {
    OledDisplayModel m;
    m.title = "SESSION";
    const std::string secLabel = view.activeSection.has_value()
                                     ? ("S" + std::to_string(view.activeSection->value()))
                                     : "NONE";
    m.detail = "TRK:" + std::to_string(project.tracks().size()) +
               " SEC:" + secLabel +
               " MUTE:" + std::to_string(mutedTrackCount);
    m.statusTag = (view.playbackMode == core::PlaybackDomainMode::Arranger)
                      ? (view.transportRunning ? "ARR-PLAY" : "ARR-STOP")
                      : (view.transportRunning ? "PLAY" : "STOP");
    return m;
}

NumericDisplayModel renderSessionNumeric(const SessionViewState& view) {
    NumericDisplayModel m{};
    if (view.activeSection.has_value()) {
        const unsigned v = view.activeSection->value();
        m.chars = {'S', static_cast<char>('0' + (v / 10u)), static_cast<char>('0' + (v % 10u)), ' '};
    } else {
        m.chars = {'S', 'E', 'S', 'S'};
    }
    m.dots[3] = view.transportRunning;
    return m;
}

std::vector<ExtendedUiAction> handleArrangerPad(
    const core::Project& project,
    const core::Arrangement& arrangement,
    const ArrangerViewState& view,
    PadCoord pad,
    bool pressed) {
    std::vector<ExtendedUiAction> actions;
    if (!pressed || pad.col >= kGridCols || pad.row >= kGridRows || view.ticksPerCol == 0) {
        return actions;
    }

    const std::size_t trackIdx = view.trackScroll + pad.row;
    if (trackIdx >= project.tracks().size()) return actions;
    const auto& track = project.tracks()[trackIdx];

    const std::uint64_t colOffset =
        static_cast<std::uint64_t>(pad.col) * static_cast<std::uint64_t>(view.ticksPerCol);
    if (view.scrollTicks > std::numeric_limits<std::uint64_t>::max() - colOffset) {
        return actions;
    }
    const std::uint64_t cellTick = view.scrollTicks + colOffset;

    for (const auto& reg : arrangement.regions()) {
        if (reg.trackId != track.id()) continue;
        const std::uint64_t regStart = reg.start.value();
        const std::uint64_t regEnd = regStart + reg.length.value();
        if (cellTick >= regStart && cellTick < regEnd) {
            actions.push_back(RemoveArrangementRegionAction{reg.id});
            return actions;
        }
    }

    if (!track.clips().empty()) {
        const auto& firstClip = track.clips().front();
        auto start = core::AbsoluteTick::create(cellTick);
        if (start) {
            actions.push_back(PlaceArrangementRegionAction{
                track.id(), core::clipIdOf(firstClip), *start, core::clipLoopLengthOf(firstClip)});
        }
    }
    return actions;
}

ArrangerGridViewModel renderArrangerGridView(
    const core::Project& project,
    const core::Arrangement& arrangement,
    const ArrangerViewState& view,
    std::optional<core::AbsoluteTick> playhead) {
    ArrangerGridViewModel vm{};
    if (view.ticksPerCol == 0) return vm;

    if (playhead.has_value() && playhead->value() >= view.scrollTicks) {
        const std::uint64_t rel = (playhead->value() - view.scrollTicks) / view.ticksPerCol;
        if (rel < kGridCols) vm.playheadCol = static_cast<std::uint8_t>(rel);
    }

    for (std::uint8_t row = 0; row < kGridRows; ++row) {
        const std::size_t trackIdx = view.trackScroll + row;
        if (trackIdx >= project.tracks().size()) continue;
        const auto& track = project.tracks()[trackIdx];

        for (std::uint8_t col = 0; col < kGridCols; ++col) {
            const std::uint64_t cellTick =
                view.scrollTicks +
                static_cast<std::uint64_t>(col) * static_cast<std::uint64_t>(view.ticksPerCol);
            for (const auto& reg : arrangement.regions()) {
                if (reg.trackId != track.id()) continue;
                const std::uint64_t regStart = reg.start.value();
                const std::uint64_t regEnd = regStart + reg.length.value();
                if (cellTick >= regStart && cellTick < regEnd) {
                    vm.cells[row][col] = (cellTick == regStart)
                                             ? ArrangerPadRole::RegionStart
                                             : ArrangerPadRole::RegionBody;
                    break;
                }
            }
        }
    }
    return vm;
}

OledDisplayModel renderArrangerOled(
    const core::Arrangement& arrangement,
    const ArrangerViewState& view) {
    OledDisplayModel m;
    m.title = "ARRANGER";
    m.detail = "REG:" + std::to_string(arrangement.regions().size()) +
               " POS:" + std::to_string(view.scrollTicks);
    m.statusTag = (view.playbackMode == core::PlaybackDomainMode::Session)
                      ? (view.transportRunning ? "SES-PLAY" : "SES-STOP")
                      : (view.transportRunning ? "PLAY" : "STOP");
    return m;
}

NumericDisplayModel renderArrangerNumeric(const ArrangerViewState& view) {
    NumericDisplayModel m{};
    m.chars = {'A', 'R', 'R', ' '};
    m.dots[3] = view.transportRunning;
    return m;
}

QueuePlaybackModeAction requestModeTransitionAction(
    core::PlaybackDomainMode targetMode,
    core::AbsoluteTick boundaryTick) noexcept {
    return QueuePlaybackModeAction{targetMode, boundaryTick};
}

ExtendedUiAction handleToolCommand(TimedClipViewState& view, ToolCommandKind cmd) {
    switch (cmd) {
        case ToolCommandKind::ToggleCrossScreen:
            view.grid.crossScreenEnabled = !view.grid.crossScreenEnabled;
            return ToggleCrossScreenAction{view.grid.crossScreenEnabled};
        case ToolCommandKind::MultiplyClip:
            return MultiplyClipAction{view.multiplyFactor};
        case ToolCommandKind::ToggleLiveRecord:
            view.liveRecording = !view.liveRecording;
            return ToggleLiveRecordAction{view.liveRecording};
        case ToolCommandKind::Undo:
            return UndoAction{};
        case ToolCommandKind::Redo:
            return RedoAction{};
    }
    return UndoAction{};
}

ExtendedUiAction handleKitRowMutePad(
    core::TrackId trackId,
    core::ClipId clipId,
    core::DrumRowId rowId,
    bool currentlyMuted) noexcept {
    return ToggleDrumRowMuteAction{trackId, clipId, rowId, !currentlyMuted};
}

OledDisplayModel renderToolOled(
    const TimedClipViewState& view,
    std::optional<core::ParameterId> activeParam,
    std::optional<std::int32_t> activeParamValue) {
    OledDisplayModel m;
    if (activeParam.has_value()) {
        m.title = "PARAM #" + std::to_string(activeParam->value());
        m.detail = activeParamValue.has_value() ? ("VAL:" + std::to_string(*activeParamValue)) : "UNSET";
    } else if (view.liveRecording) {
        m.title = "LIVE REC";
        m.detail = view.grid.crossScreenEnabled ? "XSCR:ON" : "XSCR:OFF";
    } else if (view.grid.crossScreenEnabled) {
        m.title = "CROSS-SCREEN";
        m.detail = "MUL:" + std::to_string(view.multiplyFactor) + "X";
    } else {
        m.title = "CLIP TOOLS";
        m.detail = "MUL:" + std::to_string(view.multiplyFactor) + "X";
    }
    m.statusTag = view.grid.transportRunning ? "PLAY" : "STOP";
    return m;
}

NumericDisplayModel renderToolNumeric(
    const TimedClipViewState& view,
    std::optional<core::ParameterId> activeParam) {
    NumericDisplayModel m{};
    if (activeParam.has_value()) {
        const unsigned id = activeParam->value() % 1000u;
        m.chars = {
            'P',
            static_cast<char>('0' + (id / 100u)),
            static_cast<char>('0' + ((id / 10u) % 10u)),
            static_cast<char>('0' + (id % 10u))
        };
    } else if (view.liveRecording) {
        m.chars = {'R', 'E', 'C', ' '};
        m.dots[0] = true;
    } else if (view.grid.crossScreenEnabled) {
        m.chars = {'X', 'S', 'C', 'R'};
    } else {
        const unsigned f = std::min<unsigned>(view.multiplyFactor, 9u);
        m.chars = {'M', 'U', 'L', static_cast<char>('0' + f)};
    }
    m.dots[3] = view.grid.transportRunning;
    return m;
}

} // namespace deluge::adapters::ui
