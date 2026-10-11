// SPDX-License-Identifier: GPL-3.0-or-later
#include "handoff.hpp"

namespace deluge::core {
std::expected<PreparedPlayback, PlaybackError> prepareBoundedPlayback(
    const ClipPlayer& current, AbsoluteTick begin, AbsoluteTick end,
    std::span<const int> tickets, SchedulingLimits limits) {
    auto replacement = current;
    auto batch = replacement.scheduleBounded(begin, end, tickets, limits);
    if (!batch) return std::unexpected(batch.error());
    return PreparedPlayback(current, replacement, std::move(*batch));
}
std::expected<ClipPlayer, AdoptionError> adoptPreparedPlayback(
    const ClipPlayer& current, const PreparedPlayback& prepared) {
    const auto snapshot = current.snapshot();
    if (snapshot.id() != prepared.before_.id()) return std::unexpected(AdoptionError::WrongClip);
    if (snapshot != prepared.before_) return std::unexpected(AdoptionError::StaleSnapshot);
    if (current.state() != prepared.runtime_) return std::unexpected(AdoptionError::StaleRuntime);
    return prepared.replacement_;
}
} // namespace deluge::core
