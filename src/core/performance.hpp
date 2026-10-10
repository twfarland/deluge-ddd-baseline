// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "composition.hpp"
#include <optional>

namespace deluge::core {
struct AbsoluteTickTag;
struct ActivationIdTag;
using AbsoluteTick = CheckedValue<AbsoluteTickTag, std::uint64_t, 0, UINT64_MAX>;
using ActivationId = CheckedValue<ActivationIdTag, std::uint64_t, 1, UINT64_MAX>;
enum class PlaybackError { UnsupportedCondition, TimeOverflow, InvalidWindow, Stopped, ActivationNotIncreasing };
enum class EventKind { Off, On };
// Shell assigns ActivationId uniquely across players sharing a sink. Restart
// requires an increasing ID within this player; no global identity discovery.
struct EventIdentity final {
    ActivationId activation;
    NoteId note;
    AbsoluteTick onset;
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
// Owned inspection value: no borrowed spans or references into the player.
struct PlaybackState final {
    ActivationId activation;
    AbsoluteTick origin;
    AbsoluteTick cursor;
    bool active;
    std::vector<std::optional<AbsoluteTick>> nextOnsets; // authored note order
    std::vector<SoundingEvent> sounding; // sorted event identity order
    bool operator==(const PlaybackState&) const = default;
};

class ClipPlayer final {
public:
    static std::expected<ClipPlayer, PlaybackError> activate(const Clip&, ActivationId, AbsoluteTick origin);
    // Success commits runtime state and returns an owned batch. Failure (including
    // allocation exceptions) leaves runtime unchanged. No external output is called.
    std::expected<std::vector<TimedEvent>, PlaybackError> schedule(AbsoluteTick begin, AbsoluteTick end);
    // Commands occur at cursor only. Repeated stop there succeeds with an empty batch.
    std::expected<std::vector<TimedEvent>, PlaybackError> stop(AbsoluteTick at);
    // Clip deactivation uses exactly the same ownership/release policy as stop.
    std::expected<std::vector<TimedEvent>, PlaybackError> deactivate(AbsoluteTick at) { return stop(at); }
    // Also deactivates an active instance; release old ownership once. Onsets of
    // the new activation are emitted by the next nonempty schedule, not restart.
    std::expected<std::vector<TimedEvent>, PlaybackError> restart(AbsoluteTick at, ActivationId);
    PlaybackState state() const { return state_; }
private:
    ClipPlayer(const Clip& clip, PlaybackState state) : clip_(clip), state_(std::move(state)) {}
    Clip clip_; // private independent immutable authored snapshot
    PlaybackState state_;
};
} // namespace deluge::core
