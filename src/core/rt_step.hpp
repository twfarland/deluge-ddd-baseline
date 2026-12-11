// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "synthesis.hpp"
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <variant>
#include <vector>

namespace deluge::core::rt {

struct RtScheduleResult final {
    std::size_t eventCount;
    std::size_t ticketsConsumed;
    bool operator==(const RtScheduleResult&) const = default;
};

// Fixed-capacity steady-state real-time clip player.
// Non-RT setup (`create`, `fromPlayer`) pre-allocates all internal state and
// scratch storage once. Steady-state `scheduleInto` performs 0 dynamic heap
// allocations and preserves complete state atomically on any error.
class RtClipPlayer final {
public:
    // Non-RT setup: allocates fixed-capacity buffers once.
    static std::expected<RtClipPlayer, PlaybackError> create(
        const Clip& clip, ActivationId activation, AbsoluteTick origin, std::size_t maxSounding);

    // Non-RT setup: adopts an existing host ClipPlayer snapshot/runtime state
    // (including repositioned, resumed, or published players).
    static std::expected<RtClipPlayer, PlaybackError> fromPlayer(
        const ClipPlayer& player, std::size_t maxSounding);

    // Steady-state RT step: 0 dynamic heap allocations.
    // Writes scheduled events into `eventBuffer`. On error, player state is
    // unchanged; contents of `eventBuffer` are unspecified.
    std::expected<RtScheduleResult, PlaybackError> scheduleInto(
        AbsoluteTick begin, AbsoluteTick end,
        std::span<const int> tickets,
        std::span<TimedEvent> eventBuffer,
        SchedulingLimits limits);

    // Steady-state RT stop/deactivate: 0 dynamic heap allocations.
    // Emits Off for all sounding events into `releaseBuffer` and deactivates.
    std::expected<std::size_t, PlaybackError> stopInto(
        AbsoluteTick at, std::span<TimedEvent> releaseBuffer);

    // Steady-state RT re-activation: 0 dynamic heap allocations.
    // Must be stopped (or inactive); activates at `origin` with increasing `newActivation`.
    std::expected<void, PlaybackError> activateInPlace(
        ActivationId newActivation, AbsoluteTick origin);

    // Pre-allocated state snapshot for zero-allocation multi-lane rollback.
    struct StateSnapshot final {
        ActivationId activation;
        AbsoluteTick origin;
        AbsoluteTick cursor;
        MusicalPosition musicalOrigin;
        bool active;
        ConditionHistory history;
        std::vector<std::optional<AbsoluteTick>> nextOnsets;
        std::vector<SoundingEvent> sounding;
    };

    // Non-RT setup: allocates a reusable snapshot buffer sized for this player.
    StateSnapshot makeSnapshotBuffer() const;
    // Steady-state RT: 0 heap allocations when `out`/`in` came from `makeSnapshotBuffer()`.
    void captureInto(StateSnapshot& out) const noexcept;
    void restoreFrom(const StateSnapshot& in) noexcept;

    ActivationId activation() const noexcept { return activation_; }
    AbsoluteTick origin() const noexcept { return origin_; }
    AbsoluteTick cursor() const noexcept { return cursor_; }
    MusicalPosition musicalOrigin() const noexcept { return musicalOrigin_; }
    bool active() const noexcept { return active_; }
    const ConditionHistory& history() const & noexcept { return history_; }
    const ConditionHistory& history() const && = delete;
    std::span<const std::optional<AbsoluteTick>> nextOnsets() const & noexcept { return nextOnsets_; }
    std::span<const std::optional<AbsoluteTick>> nextOnsets() const && = delete;
    std::span<const SoundingEvent> sounding() const & noexcept { return sounding_; }
    std::span<const SoundingEvent> sounding() const && = delete;
    std::size_t maxSounding() const noexcept { return maxSounding_; }
    Clip snapshot() const { return clip_; } // non-RT owned inspection

private:
    struct RollbackToken final {
        AbsoluteTick cursor;
        ConditionHistory history;
        bool active;
    };
    RollbackToken captureRollback() const noexcept { return {cursor_, history_, active_}; }
    void restoreRollback(const RollbackToken& token) noexcept;

    friend struct RtStepFriend;

    RtClipPlayer(Clip clip, ActivationId activation, AbsoluteTick origin, AbsoluteTick cursor,
                 MusicalPosition musicalOrigin, bool active, ConditionHistory history,
                 std::size_t maxSounding);

    Clip clip_;
    ActivationId activation_;
    AbsoluteTick origin_;
    AbsoluteTick cursor_;
    MusicalPosition musicalOrigin_;
    bool active_;
    ConditionHistory history_{};
    std::size_t maxSounding_;

    // Pre-allocated state + staging buffers (equal fixed capacity; swapped on commit).
    std::vector<std::optional<AbsoluteTick>> nextOnsets_;
    std::vector<std::optional<AbsoluteTick>> stagedNextOnsets_;
    std::vector<SoundingEvent> sounding_;
    std::vector<SoundingEvent> stagedSounding_;

    // Pre-allocated per-tick condition scratch buffers (capacity == clip_.notes().size()).
    std::vector<std::size_t> onsetsScratch_;
    std::vector<ConditionOnset> groupScratch_;
    std::vector<std::size_t> orderScratch_;
    std::vector<std::uint8_t> passedScratch_;
};

// Steady-state RT sample-time mapping: 0 dynamic heap allocations.
// Writes mapped events into `outputBuffer` in exact input order.
std::expected<std::size_t, SampleClockError> mapSampleEventsInto(
    const SampleClock& clock,
    std::span<const TimedEvent> events,
    std::span<SampleEvent> outputBuffer);

// Fixed-capacity steady-state real-time mono sine/ADSR renderer.
// Non-RT setup (`create`) pre-allocates voice and radix-index scratch once.
// Steady-state `renderInto` performs 0 dynamic heap allocations and leaves
// renderer state unchanged on any error.
class RtRenderer final {
public:
    static std::expected<RtRenderer, audio::RenderError> create(
        SampleRate rate, audio::SinePatch patch, SampleFrame origin,
        std::size_t maxVoices, std::size_t maxEventsPerBlock);

    // Steady-state RT render: 0 dynamic heap allocations.
    // Writes `end - begin` mono float samples into `monoBuffer`.
    // On error, `cursor()` and `voices()` are unchanged.
    std::expected<std::size_t, audio::RenderError> renderInto(
        SampleFrame begin, SampleFrame end,
        std::span<const SampleEvent> events,
        std::span<float> monoBuffer,
        audio::RenderLimits limits);

    SampleRate rate() const noexcept { return rate_; }
    const audio::SinePatch& patch() const & noexcept { return patch_; }
    const audio::SinePatch& patch() const && = delete;
    SampleFrame cursor() const noexcept { return cursor_; }
    std::span<const audio::Voice> voices() const & noexcept { return voices_; }
    std::span<const audio::Voice> voices() const && = delete;
    std::size_t maxVoices() const noexcept { return maxVoices_; }
    std::size_t maxEventsPerBlock() const noexcept { return maxEventsPerBlock_; }

private:
    using IdentityKey = std::array<unsigned char, 29>;
    struct IdentityEntry final {
        IdentityKey key;
        std::size_t input;
    };
    struct ActiveVoice final {
        audio::Voice voice;
        std::size_t group;
        std::size_t previous;
        std::size_t next;
    };

    RtRenderer(SampleRate rate, audio::SinePatch patch, SampleFrame origin,
               std::size_t maxVoices, std::size_t maxEventsPerBlock);

    SampleRate rate_;
    audio::SinePatch patch_;
    SampleFrame cursor_;
    std::size_t maxVoices_;
    std::size_t maxEventsPerBlock_;

    std::vector<audio::Voice> voices_;
    std::vector<IdentityEntry> entriesScratch_;
    std::vector<IdentityEntry> radixScratch_;
    std::vector<std::size_t> groupsScratch_;
    std::vector<std::size_t> slotsScratch_;
    std::vector<ActiveVoice> activeScratch_;
};

struct RtStepBuffers final {
    std::span<TimedEvent> timedEvents;
    std::span<SampleEvent> sampleEvents;
    std::span<float> monoAudio;
};

struct RtStepResult final {
    std::size_t timedEventCount;
    std::size_t sampleEventCount;
    std::size_t framesRendered;
    std::size_t ticketsConsumed;
    bool operator==(const RtStepResult&) const = default;
};

enum class RtStepErrorKind { Playback, SampleClock, Render };

struct RtStepError final {
    RtStepErrorKind kind;
    std::variant<PlaybackError, SampleClockError, audio::RenderError> detail;
    bool operator==(const RtStepError&) const = default;
};

struct RtStepParams final {
    AbsoluteTick tickBegin;
    AbsoluteTick tickEnd;
    SampleFrame frameBegin;
    SampleFrame frameEnd;
    std::span<const int> tickets;
    SchedulingLimits schedLimits;
    audio::RenderLimits renderLimits;
};

// Combined steady-state RT audio-block step: schedule -> sample map -> render.
// Performs 0 dynamic heap allocations. If sample mapping or rendering fails
// after scheduling, rolls back `player` atomically with 0 allocations so both
// `player` and `renderer` remain in their pre-step state.
std::expected<RtStepResult, RtStepError> stepAudioBlock(
    RtClipPlayer& player,
    const SampleClock& clock,
    RtRenderer& renderer,
    const RtStepParams& params,
    RtStepBuffers buffers);

} // namespace deluge::core::rt
