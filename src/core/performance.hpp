// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "composition.hpp"
#include <optional>
#include <array>

namespace deluge::core {
struct AbsoluteTickTag;
struct ActivationIdTag;
struct MusicalPositionTag;
using MusicalPosition = CheckedValue<MusicalPositionTag, std::uint64_t, 0, UINT64_MAX>;
using AbsoluteTick = CheckedValue<AbsoluteTickTag, std::uint64_t, 0, UINT64_MAX>;
using ActivationId = CheckedValue<ActivationIdTag, std::uint64_t, 1, UINT64_MAX>;
enum class PlaybackError { TimeOverflow, InvalidWindow, Stopped, ActivationNotIncreasing,
    InsufficientTickets, InvalidTicket, InvalidConditionBatch,
    EventLimit, SoundingLimit, DueTickLimit };
struct HistoryOutcome final {
    bool passed;
    AbsoluteTick tick;
    bool operator==(const HistoryOutcome&) const = default;
};
using ConditionHistory = std::array<std::optional<HistoryOutcome>, 19>; // p/5 - 1
struct ConditionOnset final { Pitch lane; NoteId note; Condition condition; };
struct ConditionEvaluation final {
    std::vector<bool> passed; // input order; selection order is lane then note
    ConditionHistory history;
    std::size_t ticketsConsumed;
};
// Functional simultaneous batch. Known history must be strictly before tick;
// same-tick keys use fallback, future-dated history is an error. All supplied
// tickets, including unused suffix, are checked to be in [0,20). Errors expose
// neither partial decisions/history nor partial consumption.
std::expected<ConditionEvaluation, PlaybackError> evaluateConditions(
    std::span<const ConditionOnset>, AbsoluteTick, std::uint64_t repeatIndex,
    const ConditionHistory&, std::span<const int> tickets);
enum class EventKind { Off, On };
// Shell assigns ActivationId uniquely across players sharing a sink. Restart
// requires an increasing ID within this player; no global identity discovery.
struct EventIdentity final {
    ActivationId activation;
    NoteId note;
    AbsoluteTick onset;
    // Only resumed voices carry their actual past musical head. Physical onset
    // remains the resume tick; all ordinary scheduled identities retain null.
    std::optional<MusicalPosition> musicalOccurrence = std::nullopt;
    bool operator==(const EventIdentity&) const = default;
};
struct TimedEvent final {
    AbsoluteTick tick;
    EventKind kind;
    EventIdentity identity;
    Pitch pitch;
    Velocity velocity;
    bool operator==(const TimedEvent&) const = default;
};
struct SoundingEvent final {
    EventIdentity identity;
    Pitch pitch;
    Velocity velocity;
    std::optional<AbsoluteTick> release; // null = sustained until explicit stop
    bool operator==(const SoundingEvent&) const = default;
};
struct ScheduledBatch final { std::vector<TimedEvent> events; std::size_t ticketsConsumed; };
// Finite per-call bounds. size_t counts match container sizes without narrowing;
// zero is a real bound. These do not bound copying, allocation or total CPU cost.
struct SchedulingLimits final {
    std::size_t events;
    std::size_t sounding;
    std::size_t dueTicks;
};
// Owned inspection value: no borrowed spans or references into the player.
struct PlaybackState final {
    ActivationId activation;
    AbsoluteTick origin;
    AbsoluteTick cursor;
    bool active;
    std::vector<std::optional<AbsoluteTick>> nextOnsets; // authored note order
    std::vector<SoundingEvent> sounding; // sorted pitched lane / identity order
    ConditionHistory history{};
    MusicalPosition musicalOrigin = *MusicalPosition::create(0);
    bool operator==(const PlaybackState&) const = default;
};

enum class PublicationError { InvalidCursor, WrongClip, StaleClip, Stopped, LoopResize, TimeOverflow };
struct PublishedClip;
struct RepositionedClip;
struct ResumedClip;
// Finite per-resume bounds; zero is valid. events includes all old Offs plus
// resumed Ons; sounding bounds replacement voices; occurrences bounds processed
// eligible past heads (including unsupported conditional candidates). These do
// not bound authored snapshot copying/sorting, allocations or total CPU cost.
struct ResumeLimits final { std::size_t events; std::size_t sounding; std::size_t occurrences; };
enum class ResumeError { InvalidCursor, ActivationNotIncreasing, EventLimit, TimeOverflow,
    OccurrenceLimit, UnsupportedCondition, SoundingLimit };
enum class RepositionError { InvalidCursor, ActivationNotIncreasing, TimeOverflow };
class ClipPlayer;
// Functional cursor-boundary Always-tail resumption with fresh activation/history.
// Strict past-head / unended-tail boundaries; natural heads at destination remain
// the scheduler's responsibility. Conditional past candidates reject, not skip.
// Errors/allocations expose no partial proposal and never mutate caller inputs.
std::expected<ResumedClip, ResumeError> resumeClip(
    const ClipPlayer&, AbsoluteTick at, MusicalPosition destination, ActivationId newActivation, ResumeLimits);
std::expected<RepositionedClip, RepositionError> repositionClip(
    const ClipPlayer&, AbsoluteTick at, MusicalPosition destination, ActivationId newActivation);
std::expected<PublishedClip, PublicationError> publishClip(
    const ClipPlayer&, const Clip& expectedBefore, const Clip& after, AbsoluteTick at);

class ClipPlayer final {
public:
    static std::expected<ClipPlayer, PlaybackError> activate(const Clip&, ActivationId, AbsoluteTick origin);
    // Success commits runtime state and returns an owned batch. Failure (including
    // allocation exceptions) leaves runtime unchanged. No external output is called.
    // Both schedule overloads are explicitly unbounded host conveniences.
    // Convenience with no tickets: fails explicitly if a random draw is needed.
    std::expected<std::vector<TimedEvent>, PlaybackError> schedule(AbsoluteTick begin, AbsoluteTick end);
    // Caller advances script offset by ticketsConsumed only on success.
    std::expected<ScheduledBatch, PlaybackError> schedule(AbsoluteTick begin, AbsoluteTick end,
                                                         std::span<const int> tickets);
    // Explicitly finite scheduling only; stop/restart/publication are not bounded.
    // Errors expose no batch/consumption and preserve all runtime state. Tickets
    // remain caller-owned. No implicit truncation or external sink transaction.
    std::expected<ScheduledBatch, PlaybackError> scheduleBounded(
        AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets, SchedulingLimits);
    // Commands occur at cursor only. Repeated stop there succeeds with an empty batch.
    std::expected<std::vector<TimedEvent>, PlaybackError> stop(AbsoluteTick at);
    // Clip deactivation uses exactly the same ownership/release policy as stop.
    std::expected<std::vector<TimedEvent>, PlaybackError> deactivate(AbsoluteTick at) { return stop(at); }
    // Also deactivates an active instance; release old ownership once. Onsets of
    // the new activation are emitted by the next nonempty schedule, not restart.
    std::expected<std::vector<TimedEvent>, PlaybackError> restart(AbsoluteTick at, ActivationId);
    PlaybackState state() const { return state_; }
    Clip snapshot() const { return clip_; } // owned authored inspection
private:
    friend std::expected<PublishedClip, PublicationError> publishClip(
        const ClipPlayer&, const Clip&, const Clip&, AbsoluteTick);
    friend std::expected<RepositionedClip, RepositionError> repositionClip(
        const ClipPlayer&, AbsoluteTick, MusicalPosition, ActivationId);
    friend std::expected<ResumedClip, ResumeError> resumeClip(
        const ClipPlayer&, AbsoluteTick, MusicalPosition, ActivationId, ResumeLimits);
    ClipPlayer(const Clip& clip, PlaybackState state) : clip_(clip), state_(std::move(state)) {}
    std::expected<ScheduledBatch, PlaybackError> scheduleImpl(
        AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets,
        std::optional<SchedulingLimits>);
    Clip clip_; // private independent immutable authored snapshot
    PlaybackState state_;
};
// Shell adopts player and applies releases exactly once, retiring the old player.
// Inputs remain unchanged, including on allocation exceptions. No condition draws.
struct PublishedClip final { ClipPlayer player; std::vector<TimedEvent> releases; };
// Owned head-only proposal; shell accepts releases before retiring old ownership.
// No chase, tickets, immediate On, sink transaction or RT guarantee.
struct RepositionedClip final { ClipPlayer player; std::vector<TimedEvent> releases; };
// Allocating forward Always-tail proposal. Old Offs precede resumed Ons;
// no historical condition decisions, tickets, sink callbacks or RT guarantee.
struct ResumedClip final { ClipPlayer player; std::vector<TimedEvent> events; };
} // namespace deluge::core
