// SPDX-License-Identifier: GPL-3.0-or-later
#include "performance.hpp"
#include <algorithm>

namespace deluge::core {
namespace {
std::optional<AbsoluteTick> add(AbsoluteTick tick, std::uint32_t amount) {
    if (UINT64_MAX - tick.value() < amount) return std::nullopt;
    return *AbsoluteTick::create(tick.value() + amount);
}
std::optional<MusicalPosition> musicalAt(const PlaybackState& state, AbsoluteTick at) {
    const auto elapsed = at.value() - state.origin.value();
    if (elapsed > UINT64_MAX - state.musicalOrigin.value()) return std::nullopt;
    return *MusicalPosition::create(state.musicalOrigin.value() + elapsed);
}
std::uint32_t firstOffset(const PlaybackState& state, const Note& note, std::uint32_t length) {
    const auto phase = state.musicalOrigin.value() % length;
    const auto head = note.onset().value();
    return static_cast<std::uint32_t>(head >= phase ? head - phase : length - (phase - head));
}
std::optional<AbsoluteTick> nextHead(const PlaybackState& state, AbsoluteTick due, std::uint32_t length) {
    auto physical = add(due, length);
    if (!physical || !musicalAt(state, *physical)) return std::nullopt;
    return physical;
}
bool identityLess(const EventIdentity& a, const EventIdentity& b) {
    if (a.note != b.note) return a.note.value() < b.note.value();
    if (a.onset != b.onset) return a.onset.value() < b.onset.value();
    if (!a.musicalOccurrence) return b.musicalOccurrence.has_value();
    return b.musicalOccurrence && a.musicalOccurrence->value() < b.musicalOccurrence->value();
}
TimedEvent event(AbsoluteTick tick, EventKind kind, const SoundingEvent& s) {
    return {tick, kind, s.identity, s.pitch, s.velocity};
}
std::vector<TimedEvent> releases(const PlaybackState& state, AbsoluteTick at) {
    std::vector<TimedEvent> out;
    for (const auto& s : state.sounding) out.push_back(event(at, EventKind::Off, s));
    return out;
}
struct ConditionDraws final {
    bool exclusive{false};
    std::array<bool, 19> missing{};
    std::array<std::optional<bool>, 19> direct{};
    std::array<std::optional<bool>, 19> fallback{};
};

void mergeConditionHistory(
    const ConditionDraws& draws, AbsoluteTick tick, ConditionHistory& history) noexcept {
    // Merge direct keys before complements: fresh > fallback > derived.
    auto merged = draws.direct;
    for (std::size_t k = 0; k < 19; ++k) if (!merged[k]) merged[k] = draws.fallback[k];
    for (std::size_t k = 0; k < 19; ++k) if (merged[k]) {
        history[k] = HistoryOutcome{*merged[k], tick};
        const bool derives = !draws.direct[k] || !draws.exclusive;
        const auto complement = 18u - k;
        if (derives && k != 9u && !merged[complement]) {
            history[complement] = HistoryOutcome{!*merged[k], tick};
        }
    }
}

void resolveOnsetOutcomes(
    std::span<const ConditionOnset> group,
    std::uint64_t repeatIndex,
    const ConditionHistory& history,
    const ConditionDraws& draws,
    std::vector<bool>& passed) noexcept {
    for (std::size_t i = 0; i < group.size(); ++i) {
        const auto& c = group[i].condition;
        if (std::holds_alternative<Always>(c)) {
            passed[i] = true;
        } else if (const auto* iteration = std::get_if<Iteration>(&c)) {
            passed[i] = repeatIndex % iteration->denominator() == static_cast<unsigned>(iteration->numerator() - 1);
        } else if (const auto* f = std::get_if<FreshPercent>(&c)) {
            if (!draws.exclusive) passed[i] = *draws.direct[f->percent.value() / 5u - 1u];
        } else if (const auto* l = std::get_if<LatchedPercent>(&c)) {
            const auto k = l->percent.value() / 5u - 1u;
            passed[i] = draws.missing[k] ? *draws.fallback[k] : history[k]->passed;
        }
    }
}

std::optional<AbsoluteTick> findEarliestDueTick(const PlaybackState& state, AbsoluteTick end) noexcept {
    std::optional<AbsoluteTick> due;
    auto consider = [&](std::optional<AbsoluteTick> t) noexcept {
        if (t && t->value() < end.value() && (!due || t->value() < due->value())) due = t;
    };
    for (auto t : state.nextOnsets) consider(t);
    for (const auto& s : state.sounding) consider(s.release);
    return due;
}

std::expected<void, PlaybackError> emitPassedOnsetsAtTick(
    const Clip& clip,
    AbsoluteTick due,
    std::span<const std::size_t> onsets,
    const std::vector<bool>& passed,
    std::optional<SchedulingLimits> limits,
    PlaybackState& next,
    std::vector<TimedEvent>& out) {
    const auto notes = clip.notes();
    for (std::size_t member = 0; member < onsets.size(); ++member) {
        const auto i = onsets[member];
        next.nextOnsets[i] = nextHead(next, due, clip.loopLength().value());
        if (!passed[member]) continue;
        const auto& n = notes[i];
        std::optional<AbsoluteTick> release;
        const auto articulation = n.articulation();
        if (const auto* gate = std::get_if<FiniteGate>(&articulation)) {
            release = add(due, gate->duration.value());
            if (!release || !musicalAt(next, *release)) return std::unexpected(PlaybackError::TimeOverflow);
            next.nextOnsets[i] = nextHead(next, due, clip.loopLength().value());
        } else {
            next.nextOnsets[i] = std::nullopt;
        }
        SoundingEvent s{{next.activation, n.id(), due}, n.pitch(), n.velocity(), release};
        if (limits && out.size() == limits->events) return std::unexpected(PlaybackError::EventLimit);
        if (limits && next.sounding.size() == limits->sounding) return std::unexpected(PlaybackError::SoundingLimit);
        out.push_back(event(due, EventKind::On, s));
        next.sounding.push_back(s);
    }
    std::sort(next.sounding.begin(), next.sounding.end(), [](const auto& a, const auto& b) {
        if (a.pitch != b.pitch) return a.pitch.value() < b.pitch.value();
        return identityLess(a.identity, b.identity);
    });
    return {};
}
}
std::expected<ConditionEvaluation, PlaybackError> evaluateConditions(
    std::span<const ConditionOnset> group, AbsoluteTick tick, std::uint64_t repeatIndex,
    const ConditionHistory& history, std::span<const int> tickets) {
    for (int ticket : tickets)
        if (ticket < 0 || ticket >= 20) return std::unexpected(PlaybackError::InvalidTicket);
    for (const auto& h : history)
        if (h && h->tick.value() > tick.value()) return std::unexpected(PlaybackError::InvalidConditionBatch);
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < group.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j)
            if (group[i].note == group[j].note) return std::unexpected(PlaybackError::InvalidConditionBatch);
        order.push_back(i);
    }
    std::sort(order.begin(), order.end(), [&](auto a, auto b) {
        if (group[a].lane != group[b].lane) return group[a].lane.value() < group[b].lane.value();
        return group[a].note.value() < group[b].note.value();
    });
    ConditionEvaluation out{std::vector<bool>(group.size(), false), history, 0};
    std::array<bool, 19> fresh{};
    ConditionDraws draws{};
    unsigned sum = 0;
    for (const auto& onset : group) {
        if (const auto* f = std::get_if<FreshPercent>(&onset.condition)) {
            auto k = f->percent.value() / 5u - 1u;
            fresh[k] = true;
            sum = std::min(21u, sum + f->percent.value() / 5u);
        }
        if (const auto* l = std::get_if<LatchedPercent>(&onset.condition)) {
            auto k = l->percent.value() / 5u - 1u;
            if (!history[k] || history[k]->tick == tick) draws.missing[k] = true;
        }
    }
    auto draw = [&]() -> std::optional<int> {
        if (out.ticketsConsumed == tickets.size()) return std::nullopt;
        return tickets[out.ticketsConsumed++];
    };
    draws.exclusive = (sum == 20u);
    if (draws.exclusive) {
        auto ticket = draw();
        if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
        unsigned boundary = 0;
        for (auto i : order) if (const auto* f = std::get_if<FreshPercent>(&group[i].condition)) {
            auto k = f->percent.value() / 5u - 1u;
            bool won = static_cast<unsigned>(*ticket) >= boundary &&
                       static_cast<unsigned>(*ticket) < boundary + f->percent.value() / 5u;
            boundary += f->percent.value() / 5u;
            out.passed[i] = won;
            draws.direct[k] = draws.direct[k].value_or(false) || won;
        }
    } else {
        for (std::size_t k = 0; k < 19; ++k) if (fresh[k]) {
            auto ticket = draw();
            if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
            draws.direct[k] = static_cast<unsigned>(*ticket) < k + 1u;
        }
    }
    for (std::size_t k = 0; k < 19; ++k) if (draws.missing[k]) {
        auto ticket = draw();
        if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
        draws.fallback[k] = static_cast<unsigned>(*ticket) < k + 1u;
    }
    resolveOnsetOutcomes(group, repeatIndex, history, draws, out.passed);
    mergeConditionHistory(draws, tick, out.history);
    return out;
}
std::expected<ClipPlayer, PlaybackError> ClipPlayer::activate(const Clip& clip, ActivationId id, AbsoluteTick origin) {
    PlaybackState state{id, origin, origin, true, {}, {}};
    for (const auto& n : clip.notes()) {
        auto onset = add(origin, n.onset().value());
        if (!onset) return std::unexpected(PlaybackError::TimeOverflow);
        state.nextOnsets.push_back(onset);
    }
    return ClipPlayer(clip, std::move(state));
}
std::expected<std::vector<TimedEvent>, PlaybackError> ClipPlayer::schedule(AbsoluteTick begin, AbsoluteTick end) {
    auto result = schedule(begin, end, {});
    if (!result) return std::unexpected(result.error());
    return std::move(result->events);
}
std::expected<ScheduledBatch, PlaybackError> ClipPlayer::schedule(AbsoluteTick begin, AbsoluteTick end,
                                                               std::span<const int> tickets) {
    return scheduleImpl(begin, end, tickets, std::nullopt);
}
std::expected<ScheduledBatch, PlaybackError> ClipPlayer::scheduleBounded(
    AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets, SchedulingLimits limits) {
    return scheduleImpl(begin, end, tickets, limits);
}
std::expected<ScheduledBatch, PlaybackError> ClipPlayer::scheduleImpl(
    AbsoluteTick begin, AbsoluteTick end, std::span<const int> tickets,
    std::optional<SchedulingLimits> limits) {
    if (begin != state_.cursor || end.value() < begin.value())
        return std::unexpected(PlaybackError::InvalidWindow);
    if (!state_.active) return std::unexpected(PlaybackError::Stopped);
    for (int ticket : tickets)
        if (ticket < 0 || ticket >= 20) return std::unexpected(PlaybackError::InvalidTicket);
    if (limits && state_.sounding.size() > limits->sounding)
        return std::unexpected(PlaybackError::SoundingLimit);
    if (begin == end) return ScheduledBatch{{}, 0};
    if (!musicalAt(state_, end)) return std::unexpected(PlaybackError::TimeOverflow);
    std::size_t consumed = 0;
    std::size_t dueTicks = 0;
    auto next = state_;
    std::vector<TimedEvent> out;
    const auto notes = clip_.notes();
    for (;;) {
        auto due = findEarliestDueTick(next, end);
        if (!due) break;
        if (limits) {
            if (dueTicks == limits->dueTicks) return std::unexpected(PlaybackError::DueTickLimit);
            ++dueTicks;
        }
        for (const auto& s : next.sounding) if (s.release == due) {
            if (limits && out.size() == limits->events) return std::unexpected(PlaybackError::EventLimit);
            out.push_back(event(*due, EventKind::Off, s));
        }
        std::erase_if(next.sounding, [&](const auto& s) { return s.release == due; });
        std::vector<std::size_t> onsets;
        for (std::size_t i = 0; i < notes.size(); ++i)
            if (next.nextOnsets[i] == due) onsets.push_back(i);
        std::sort(onsets.begin(), onsets.end(), [&](auto a, auto b) {
            if (notes[a].pitch() != notes[b].pitch()) return notes[a].pitch().value() < notes[b].pitch().value();
            return notes[a].id().value() < notes[b].id().value();
        });
        std::vector<ConditionOnset> group;
        for (auto i : onsets) group.push_back({notes[i].pitch(), notes[i].id(), notes[i].condition()});
        auto evaluation = evaluateConditions(group, *due,
            musicalAt(next, *due)->value() / clip_.loopLength().value(), next.history, tickets.subspan(consumed));
        if (!evaluation) return std::unexpected(evaluation.error());
        consumed += evaluation->ticketsConsumed;
        next.history = evaluation->history;
        auto emitted = emitPassedOnsetsAtTick(clip_, *due, onsets, evaluation->passed, limits, next, out);
        if (!emitted) return std::unexpected(emitted.error());
    }
    next.cursor = end;
    state_ = std::move(next);
    return ScheduledBatch{std::move(out), consumed};
}
std::expected<std::vector<TimedEvent>, PlaybackError> ClipPlayer::stop(AbsoluteTick at) {
    if (at != state_.cursor) return std::unexpected(PlaybackError::InvalidWindow);
    auto out = releases(state_, at); // allocate before mutation
    state_.sounding.clear();
    for (auto& onset : state_.nextOnsets) onset.reset();
    state_.active = false;
    state_.history = {};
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
std::expected<RepositionedClip, RepositionError> repositionClip(
    const ClipPlayer& current, AbsoluteTick at, MusicalPosition destination, ActivationId id) {
    if (at != current.state_.cursor) return std::unexpected(RepositionError::InvalidCursor);
    if (id.value() <= current.state_.activation.value())
        return std::unexpected(RepositionError::ActivationNotIncreasing);
    PlaybackState next{id, at, at, true, {}, {}, {}, destination};
    for (const auto& note : current.clip_.notes()) {
        auto head = add(at, firstOffset(next, note, current.clip_.loopLength().value()));
        if (!head) return std::unexpected(RepositionError::TimeOverflow);
        if (!musicalAt(next, *head)) head.reset();
        next.nextOnsets.push_back(head);
    }
    auto out = releases(current.state_, at);
    return RepositionedClip{ClipPlayer(current.clip_, std::move(next)), std::move(out)};
}
std::expected<ResumedClip, ResumeError> resumeClip(
    const ClipPlayer& current, AbsoluteTick at, MusicalPosition destination, ActivationId id, ResumeLimits limits) {
    if (at != current.state_.cursor) return std::unexpected(ResumeError::InvalidCursor);
    if (id.value() <= current.state_.activation.value())
        return std::unexpected(ResumeError::ActivationNotIncreasing);
    // Precheck before reposition's unbounded release helper.
    if (current.state_.sounding.size() > limits.events) return std::unexpected(ResumeError::EventLimit);
    auto mapped = repositionClip(current, at, destination, id);
    if (!mapped) return std::unexpected(ResumeError::TimeOverflow);
    auto& next = mapped->player.state_;
    auto out = std::move(mapped->releases);
    const auto notes = current.clip_.notes();
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < notes.size(); ++i) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](auto a, auto b) {
        if (notes[a].pitch() != notes[b].pitch()) return notes[a].pitch().value() < notes[b].pitch().value();
        return notes[a].id().value() < notes[b].id().value();
    });
    std::size_t processed = 0;
    const auto d = destination.value();
    const auto length = current.clip_.loopLength().value();
    for (auto i : order) {
        const auto& n = notes[i];
        const auto onset = n.onset().value();
        if (d <= onset) continue;
        const auto articulation = n.articulation();
        const auto* gate = std::get_if<FiniteGate>(&articulation);
        // Direct inclusive k range: onset+kL lies in [max(0,D-duration+1),D-1].
        // No traversal of elapsed loops, no negative heads, no candidate materialization.
        std::uint64_t first = 0, last = 0;
        if (gate) {
            const auto duration = gate->duration.value();
            const auto lower = d >= duration ? d - duration + 1 : 0;
            if (lower > onset) {
                const auto distance = lower - onset;
                first = distance / length + (distance % length != 0);
            }
            last = (d - 1 - onset) / length;
            if (first > last) continue;
        }
        for (auto k = first;;) {
            if (processed == limits.occurrences) return std::unexpected(ResumeError::OccurrenceLimit);
            ++processed;
            if (!std::holds_alternative<Always>(n.condition()))
                return std::unexpected(ResumeError::UnsupportedCondition);
            // k is range-checked above: this multiplication and addition fit below D.
            const auto h = gate ? onset + k * length : 0;
            std::optional<AbsoluteTick> release;
            if (gate) {
                const auto remaining = gate->duration.value() - (d - h);
                if (remaining > UINT64_MAX - at.value() || remaining > UINT64_MAX - d)
                    return std::unexpected(ResumeError::TimeOverflow);
                release = *AbsoluteTick::create(at.value() + remaining);
            }
            if (out.size() == limits.events) return std::unexpected(ResumeError::EventLimit);
            if (next.sounding.size() == limits.sounding) return std::unexpected(ResumeError::SoundingLimit);
            SoundingEvent s{{id, n.id(), at, *MusicalPosition::create(h)}, n.pitch(), n.velocity(), release};
            out.push_back(event(at, EventKind::On, s));
            next.sounding.push_back(s);
            if (!gate) next.nextOnsets[i].reset();
            if (k == last) break;
            ++k;
        }
    }
    return ResumedClip{std::move(mapped->player), std::move(out)};
}
std::expected<PublishedClip, PublicationError> publishClip(
    const ClipPlayer& player, const Clip& before, const Clip& after, AbsoluteTick at) {
    // Precedence is cursor, identity, complete semantic snapshot, active, length,
    // then checked future-head arithmetic. All work is private until returned.
    if (at != player.state_.cursor) return std::unexpected(PublicationError::InvalidCursor);
    if (before.id() != player.clip_.id() || after.id() != player.clip_.id())
        return std::unexpected(PublicationError::WrongClip);
    if (before != player.clip_) return std::unexpected(PublicationError::StaleClip);
    if (!player.state_.active) return std::unexpected(PublicationError::Stopped);
    if (after.loopLength() != player.clip_.loopLength())
        return std::unexpected(PublicationError::LoopResize);
    auto next = player.state_;
    std::vector<TimedEvent> out;
    std::erase_if(next.sounding, [&](const SoundingEvent& s) {
        auto note = std::find_if(after.notes().begin(), after.notes().end(),
                                [&](const Note& n) { return n.id() == s.identity.note; });
        const bool release = note == after.notes().end() || note->pitch() != s.pitch ||
            std::holds_alternative<FiniteGate>(note->articulation()) != s.release.has_value() ||
            s.release == at;
        if (release) out.push_back(event(at, EventKind::Off, s));
        return release;
    });
    next.nextOnsets.clear();
    for (const auto& n : after.notes()) {
        auto initial = add(next.origin, firstOffset(next, n, after.loopLength().value()));
        if (!initial) return std::unexpected(PublicationError::TimeOverflow);
        const bool suppressed = std::any_of(next.sounding.begin(), next.sounding.end(),
            [&](const SoundingEvent& s) { return s.identity.note == n.id() && !s.release; });
        if (suppressed) { next.nextOnsets.push_back(std::nullopt); continue; }
        auto onset = initial;
        if (initial->value() < at.value()) {
            const auto length = after.loopLength().value();
            const auto distance = at.value() - initial->value();
            // ceil(distance/length), without overflowing distance + length - 1.
            const auto loops = distance / length + (distance % length != 0);
            if (loops > (UINT64_MAX - initial->value()) / length) onset.reset();
            else onset = *AbsoluteTick::create(initial->value() + loops * length);
        }
        if (onset && !musicalAt(next, *onset)) onset.reset();
        next.nextOnsets.push_back(onset);
    }
    return PublishedClip{ClipPlayer(after, std::move(next)), std::move(out)};
}
} // namespace deluge::core
