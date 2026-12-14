// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "rt_step.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace deluge::core {

struct TrackIdTag;
struct DrumRowIdTag;
struct SectionIdTag;
using TrackId = CheckedValue<TrackIdTag, std::uint32_t, 1, UINT32_MAX>;
using DrumRowId = CheckedValue<DrumRowIdTag, std::uint32_t, 1, UINT32_MAX>;
// Official Deluge 4.x has 12 color-coded sections (0..11).
using SectionId = CheckedValue<SectionIdTag, std::uint8_t, 0, 11>;

enum class ProjectError {
    InvalidNoteData,
    PitchMismatch,
    DuplicateTrackId,
    DuplicateClipId,
    DuplicateDrumRowId,
    DuplicateNoteId,
    DuplicateSectionId,
    TrackKindMismatch,
    UnknownTrack,
    UnknownClip,
    UnknownSection,
    MultipleClipsPerTrackInSection,
    StaleProject,
    InvalidLaunchTick,
    NotPlaying,
    EventLimit,
    PlaybackFailure
};

// Single drum row within a KitClip, with its own independent loop length.
class KitRow final {
public:
    KitRow(const KitRow&) = default;
    KitRow(KitRow&&) = default;
    KitRow& operator=(const KitRow&) = delete;
    KitRow& operator=(KitRow&&) = delete;

    static std::expected<KitRow, ProjectError> create(
        DrumRowId id, Pitch triggerPitch, TickDuration loopLength, std::span<const Note> notes);

    DrumRowId id() const noexcept { return id_; }
    Pitch triggerPitch() const noexcept { return triggerPitch_; }
    TickDuration loopLength() const noexcept { return loopLength_; }
    std::span<const Note> notes() const & noexcept { return notes_; }
    std::span<const Note> notes() const && = delete;
    bool operator==(const KitRow&) const = default;

private:
    KitRow(DrumRowId id, Pitch triggerPitch, TickDuration loopLength, std::vector<Note> notes);
    DrumRowId id_;
    Pitch triggerPitch_;
    TickDuration loopLength_;
    std::vector<Note> notes_;
};

// Kit clip composed of drum rows that may each have independent loop lengths.
class KitClip final {
public:
    KitClip(const KitClip&) = default;
    KitClip(KitClip&&) = default;
    KitClip& operator=(const KitClip&) = delete;
    KitClip& operator=(KitClip&&) = delete;

    static std::expected<KitClip, ProjectError> create(
        ClipId id, TickDuration loopLength, std::span<const KitRow> rows);

    ClipId id() const noexcept { return id_; }
    TickDuration loopLength() const noexcept { return loopLength_; }
    std::span<const KitRow> rows() const & noexcept { return rows_; }
    std::span<const KitRow> rows() const && = delete;
    bool operator==(const KitClip&) const = default;

private:
    KitClip(ClipId id, TickDuration loopLength, std::vector<KitRow> rows);
    ClipId id_;
    TickDuration loopLength_;
    std::vector<KitRow> rows_;
};

// Pitched synth clip wrapping the validated single-clip composition aggregate.
struct SynthClip final {
    Clip clip;
    bool operator==(const SynthClip&) const = default;
};

using ClipDefinition = std::variant<SynthClip, KitClip>;

ClipId clipIdOf(const ClipDefinition& def) noexcept;
TickDuration clipLoopLengthOf(const ClipDefinition& def) noexcept;

enum class TrackKind : std::uint8_t { Synth = 0, Kit = 1, Midi = 2, Cv = 3, Audio = 4 };

class Track final {
public:
    Track(const Track&) = default;
    Track(Track&&) = default;
    Track& operator=(const Track&) = delete;
    Track& operator=(Track&&) = delete;

    static std::expected<Track, ProjectError> create(
        TrackId id, TrackKind kind, std::span<const ClipDefinition> clips);

    TrackId id() const noexcept { return id_; }
    TrackKind kind() const noexcept { return kind_; }
    std::span<const ClipDefinition> clips() const & noexcept { return clips_; }
    std::span<const ClipDefinition> clips() const && = delete;
    bool operator==(const Track&) const = default;

private:
    Track(TrackId id, TrackKind kind, std::vector<ClipDefinition> clips);
    TrackId id_;
    TrackKind kind_;
    std::vector<ClipDefinition> clips_;
};

// Session section: a launchable group of clips (at most one per Track).
class Section final {
public:
    Section(const Section&) = default;
    Section(Section&&) = default;
    Section& operator=(const Section&) = delete;
    Section& operator=(Section&&) = delete;

    // maxRepeats == 0 means indefinite/looping until manually changed.
    static std::expected<Section, ProjectError> create(
        SectionId id, std::uint16_t maxRepeats, std::span<const ClipId> clipIds);

    SectionId id() const noexcept { return id_; }
    std::uint16_t maxRepeats() const noexcept { return maxRepeats_; }
    std::span<const ClipId> clipIds() const & noexcept { return clipIds_; }
    std::span<const ClipId> clipIds() const && = delete;
    bool operator==(const Section&) const = default;

private:
    Section(SectionId id, std::uint16_t maxRepeats, std::vector<ClipId> clipIds);
    SectionId id_;
    std::uint16_t maxRepeats_;
    std::vector<ClipId> clipIds_;
};

class Project final {
public:
    Project(const Project&) = default;
    Project(Project&&) = default;
    Project& operator=(const Project&) = delete;
    Project& operator=(Project&&) = delete;

    static std::expected<Project, ProjectError> create(
        std::span<const Track> tracks, std::span<const Section> sections);

    std::span<const Track> tracks() const & noexcept { return tracks_; }
    std::span<const Track> tracks() const && = delete;
    std::span<const Section> sections() const & noexcept { return sections_; }
    std::span<const Section> sections() const && = delete;
    bool operator==(const Project&) const = default;

private:
    Project(std::vector<Track> tracks, std::vector<Section> sections);
    std::vector<Track> tracks_;
    std::vector<Section> sections_;
};

// Reversible whole-snapshot project edit transaction.
struct ProjectChange final {
    Project before;
    Project after;
    bool operator==(const ProjectChange&) const = default;
};

std::expected<ProjectChange, ProjectError> replaceProjectClip(
    const Project& project, TrackId trackId, const ClipDefinition& replacement);
std::expected<Project, ProjectError> undoProjectChange(
    const Project& current, const ProjectChange& change);
std::expected<Project, ProjectError> redoProjectChange(
    const Project& current, const ProjectChange& change);

// P013 / CORE-013: Playback mode and UI view mode are independent.
enum class PlaybackMode { Session, Arranger };
enum class ViewMode { SessionView, ClipView, ArrangerView };

struct TrackTimedEvent final {
    TrackId track;
    ClipId clip;
    std::optional<DrumRowId> drumRow; // nullopt for SynthClip, set for KitRow
    TimedEvent event;
    bool operator==(const TrackTimedEvent&) const = default;
};

struct MultiTrackStepResult final {
    std::size_t eventCount;
    std::size_t ticketsConsumed;
    bool sectionSwitched;
    bool operator==(const MultiTrackStepResult&) const = default;
};

// Fixed-capacity, zero-allocation steady-state multi-track & Kit-row RT scheduler.
// Non-RT setup (`create`) pre-allocates one RtClipPlayer per SynthClip and per
// independent KitRow, plus fixed-capacity scratch buffers. Steady-state
// `stepInto`, `requestSectionLaunch`, and `navigateView` perform 0 dynamic heap
// allocations.
class RtProjectScheduler final {
public:
    static std::expected<RtProjectScheduler, ProjectError> create(
        const Project& project,
        std::size_t maxSoundingPerLane,
        std::size_t maxEventsPerLane);

    // P013: View navigation alone NEVER changes playbackMode or activeSection.
    void navigateView(ViewMode newView) noexcept { viewMode_ = newView; }
    ViewMode viewMode() const noexcept { return viewMode_; }
    PlaybackMode playbackMode() const noexcept { return playbackMode_; }
    bool playing() const noexcept { return playing_; }
    AbsoluteTick cursor() const noexcept { return cursor_; }
    std::optional<SectionId> activeSection() const noexcept { return activeSection_; }
    std::optional<SectionId> pendingSection() const noexcept { return pendingSection_; }
    std::optional<AbsoluteTick> pendingLaunchTick() const noexcept { return pendingLaunchTick_; }

    // P013: Starting from stopped selects Arranger iff viewMode == ArrangerView,
    // else Session and immediately activates `section` (0 allocations).
    std::expected<void, ProjectError> startFromStopped(
        AbsoluteTick at, std::optional<SectionId> sessionSection);

    // Official Session multi-section playback: starts the exact set of clips marked isPlaying=1.
    std::expected<void, ProjectError> startClipsFromStopped(
        AbsoluteTick at, std::span<const ClipId> playingClips);

    // P013: Explicit section launch schedules a transition at `launchTick` and
    // overrides playbackMode to Session at launch regardless of viewMode (0 allocations).
    std::expected<void, ProjectError> requestSectionLaunch(
        SectionId target, AbsoluteTick launchTick);

    // Steady-state RT stop: emits Off for all sounding unmuted voices into
    // `releaseBuffer`, deactivates all lanes, and transitions to stopped (0 allocations).
    std::expected<std::size_t, ProjectError> stopInto(
        AbsoluteTick at, std::span<TrackTimedEvent> releaseBuffer);

    // Steady-state RT track mute/unmute (P004): muting immediately emits Off for
    // sounding voices on that track and suppresses future onsets; unmuting activates
    // active-section lanes cleanly at `at` without retroactive chasing (0 allocations).
    std::expected<std::size_t, ProjectError> setTrackMuteInto(
        TrackId track, bool muted, AbsoluteTick at, std::span<TrackTimedEvent> releaseBuffer);

    // Steady-state RT independent Kit drum-row mute/unmute (0 allocations).
    std::expected<std::size_t, ProjectError> setDrumRowMuteInto(
        TrackId track, ClipId clip, DrumRowId row, bool muted,
        AbsoluteTick at, std::span<TrackTimedEvent> releaseBuffer);

    bool isTrackMuted(TrackId track) const noexcept;
    bool isDrumRowMuted(TrackId track, ClipId clip, DrumRowId row) const noexcept;
    AbsoluteTick sectionOrigin() const noexcept { return sectionOrigin_; }

    // Steady-state RT step across all active tracks and independent Kit rows:
    // handles explicit section launches and finite Section::maxRepeats auto-advance
    // with 0 dynamic heap allocations and full atomic rollback on error.
    std::expected<MultiTrackStepResult, ProjectError> stepInto(
        AbsoluteTick begin,
        AbsoluteTick end,
        std::span<const int> tickets,
        std::span<TrackTimedEvent> outputBuffer,
        SchedulingLimits perLaneLimits);

private:
    struct LaneSlot final {
        TrackId track;
        ClipId clip;
        std::optional<DrumRowId> drumRow;
        rt::RtClipPlayer player;
        bool active;
        bool muted;
    };

    struct SectionBinding final {
        SectionId id;
        std::uint16_t maxRepeats;
        std::uint64_t cycleLength; // max clip loop length in section (0 if empty)
        std::vector<std::size_t> laneIndices; // pre-resolved during non-RT create()
    };

    RtProjectScheduler(std::vector<LaneSlot> lanes,
                       std::vector<SectionBinding> sections,
                       std::size_t maxEventsPerLane);

    const SectionBinding* findSection(SectionId id) const noexcept;
    std::optional<std::pair<SectionId, AbsoluteTick>> nextAutoAdvance() const noexcept;
    std::optional<std::pair<SectionId, AbsoluteTick>> nextTransitionInWindow(
        AbsoluteTick segBegin, AbsoluteTick end) const noexcept;
    std::expected<std::size_t, ProjectError> switchToSection(
        const SectionBinding& target, AbsoluteTick at, std::span<TrackTimedEvent> outBuffer);
    std::expected<std::pair<std::size_t, std::size_t>, ProjectError> scheduleActiveWindow(
        AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets,
        std::span<TrackTimedEvent> outBuffer, SchedulingLimits perLaneLimits);

    struct LaneBackup final {
        rt::RtClipPlayer::StateSnapshot playerState;
        bool active{false};
        bool muted{false};
    };

    struct SchedulerRollback final {
        PlaybackMode playbackMode;
        bool playing;
        AbsoluteTick cursor;
        AbsoluteTick sectionOrigin;
        std::uint64_t nextActivationId;
        std::optional<SectionId> activeSection;
        std::optional<SectionId> pendingSection;
        std::optional<AbsoluteTick> pendingLaunchTick;
    };

    SchedulerRollback captureRollback() noexcept;
    void restoreRollback(const SchedulerRollback& rb) noexcept;

    std::vector<LaneSlot> lanes_;
    std::vector<LaneBackup> laneBackups_;
    std::vector<SectionBinding> sections_;
    std::vector<TimedEvent> laneEventScratch_;
    std::vector<std::uint8_t> targetLaneMask_;

    ViewMode viewMode_{ViewMode::SessionView};
    PlaybackMode playbackMode_{PlaybackMode::Session};
    bool playing_{false};
    AbsoluteTick cursor_{*AbsoluteTick::create(0)};
    AbsoluteTick sectionOrigin_{*AbsoluteTick::create(0)};
    std::uint64_t nextActivationId_{2};
    std::optional<SectionId> activeSection_;
    std::optional<SectionId> pendingSection_;
    std::optional<AbsoluteTick> pendingLaunchTick_;
};

} // namespace deluge::core
