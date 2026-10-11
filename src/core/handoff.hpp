// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "performance.hpp"

namespace deluge::core {
enum class AdoptionError { WrongClip, StaleSnapshot, StaleRuntime };
class PreparedPlayback;
std::expected<PreparedPlayback, PlaybackError> prepareBoundedPlayback(
    const ClipPlayer&, AbsoluteTick begin, AbsoluteTick end,
    std::span<const int> tickets, SchedulingLimits);
std::expected<ClipPlayer, AdoptionError> adoptPreparedPlayback(
    const ClipPlayer&, const PreparedPlayback&);

// Immutable, independently owned evidence. Rvalues COPY too: there is deliberately
// no destructive move constructor. Neither source nor destination loses coherence.
// Copies and owned inspection may allocate/throw; this is a host handoff, not RT.
class PreparedPlayback final {
public:
    PreparedPlayback(const PreparedPlayback&) = default;
    PreparedPlayback& operator=(const PreparedPlayback&) = delete;
    Clip beforeSnapshot() const { return before_; }
    PlaybackState beforeState() const { return runtime_; }
    ScheduledBatch batch() const { return batch_; }
    std::size_t ticketsConsumed() const { return batch_.ticketsConsumed; }
private:
    friend std::expected<PreparedPlayback, PlaybackError> prepareBoundedPlayback(
        const ClipPlayer&, AbsoluteTick, AbsoluteTick, std::span<const int>, SchedulingLimits);
    friend std::expected<ClipPlayer, AdoptionError> adoptPreparedPlayback(
        const ClipPlayer&, const PreparedPlayback&);
    PreparedPlayback(const ClipPlayer& before, const ClipPlayer& replacement, ScheduledBatch batch)
        : before_(before.snapshot()), runtime_(before.state()), replacement_(replacement),
          batch_(std::move(batch)) {}
    const Clip before_;
    const PlaybackState runtime_;
    const ClipPlayer replacement_; // accessible only after complete before-value checks
    const ScheduledBatch batch_;
};
// No input mutation, external consumption, callback or partial result on failure.
// Adoption precedence: identity, complete snapshot, complete runtime. Success is
// only an owned proposal; exclusive shell ownership and output acceptance remain
// caller responsibilities. Equal restored values intentionally permit semantic ABA.
} // namespace deluge::core
