// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance.hpp"
#include <algorithm>

namespace deluge::core {
namespace {
std::optional<AbsoluteTick> add(AbsoluteTick tick, std::uint32_t amount) {
    if (UINT64_MAX - tick.value() < amount) return std::nullopt;
    return *AbsoluteTick::create(tick.value() + amount);
}
bool identityLess(const EventIdentity& a, const EventIdentity& b) {
    if (a.note != b.note) return a.note.value() < b.note.value();
    return a.onset.value() < b.onset.value();
}
TimedEvent event(AbsoluteTick tick, EventKind kind, const SoundingEvent& s) {
    return {tick, kind, s.identity, s.pitch, s.velocity};
}
std::vector<TimedEvent> releases(const PlaybackState& state, AbsoluteTick at) {
    std::vector<TimedEvent> out;
    for (const auto& s : state.sounding) out.push_back(event(at, EventKind::Off, s));
    return out;
}
}
std::expected<ClipPlayer, PlaybackError> ClipPlayer::activate(const Clip& clip, ActivationId id, AbsoluteTick origin) {
    // Validate all conditions, including notes that would not be due yet.
    for (const auto& n : clip.notes())
        if (!std::holds_alternative<Always>(n.condition()))
            return std::unexpected(PlaybackError::UnsupportedCondition);
    PlaybackState state{id, origin, origin, true, {}, {}};
    for (const auto& n : clip.notes()) {
        auto onset = add(origin, n.onset().value());
        if (!onset) return std::unexpected(PlaybackError::TimeOverflow);
        state.nextOnsets.push_back(onset);
    }
    return ClipPlayer(clip, std::move(state));
}
std::expected<std::vector<TimedEvent>, PlaybackError> ClipPlayer::schedule(AbsoluteTick begin, AbsoluteTick end) {
    if (begin != state_.cursor || end.value() < begin.value())
        return std::unexpected(PlaybackError::InvalidWindow);
    if (!state_.active) return std::unexpected(PlaybackError::Stopped);
    if (begin == end) return std::vector<TimedEvent>{}; // explicit no-op, no initial onset
    auto next = state_;
    std::vector<TimedEvent> out;
    const auto notes = clip_.notes();
    for (;;) {
        std::optional<AbsoluteTick> due;
        auto consider = [&](std::optional<AbsoluteTick> t) {
            if (t && t->value() < end.value() && (!due || t->value() < due->value())) due = t;
        };
        for (auto t : next.nextOnsets) consider(t);
        for (const auto& s : next.sounding) consider(s.release);
        if (!due) break;
        // Sounding is sorted; all offs precede all ons at the same tick.
        for (const auto& s : next.sounding)
            if (s.release == due) out.push_back(event(*due, EventKind::Off, s));
        std::erase_if(next.sounding, [&](const auto& s) { return s.release == due; });
        std::vector<std::size_t> onsets;
        for (std::size_t i = 0; i < notes.size(); ++i)
            if (next.nextOnsets[i] == due) onsets.push_back(i);
        std::sort(onsets.begin(), onsets.end(), [&](auto a, auto b) { return notes[a].id().value() < notes[b].id().value(); });
        for (auto i : onsets) {
            const auto& n = notes[i];
            std::optional<AbsoluteTick> release;
            const auto articulation = n.articulation();
            if (const auto* gate = std::get_if<FiniteGate>(&articulation)) {
                release = add(*due, gate->duration.value());
                if (!release) return std::unexpected(PlaybackError::TimeOverflow);
                // No representable subsequent onset is a horizon, not wraparound.
                next.nextOnsets[i] = add(*due, clip_.loopLength().value());
            } else next.nextOnsets[i] = std::nullopt;
            SoundingEvent s{{next.activation, n.id(), *due}, n.pitch(), n.velocity(), release};
            out.push_back(event(*due, EventKind::On, s));
            next.sounding.push_back(s);
        }
        std::sort(next.sounding.begin(), next.sounding.end(), [](const auto& a, const auto& b) { return identityLess(a.identity, b.identity); });
    }
    next.cursor = end;
    state_ = std::move(next);
    return out;
}
std::expected<std::vector<TimedEvent>, PlaybackError> ClipPlayer::stop(AbsoluteTick at) {
    if (at != state_.cursor) return std::unexpected(PlaybackError::InvalidWindow);
    auto out = releases(state_, at); // allocate before mutation
    state_.sounding.clear();
    for (auto& onset : state_.nextOnsets) onset.reset();
    state_.active = false;
    return out;
}
std::expected<std::vector<TimedEvent>, PlaybackError> ClipPlayer::restart(AbsoluteTick at, ActivationId id) {
    if (at != state_.cursor) return std::unexpected(PlaybackError::InvalidWindow);
    if (id.value() <= state_.activation.value()) return std::unexpected(PlaybackError::ActivationNotIncreasing);
    auto fresh = activate(clip_, id, at);
    if (!fresh) return std::unexpected(fresh.error());
    auto out = releases(state_, at);
    state_ = std::move(fresh->state_);
    return out;
}
} // namespace deluge::core
