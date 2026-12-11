// SPDX-License-Identifier: GPL-3.0-or-later
#include "rt_step.hpp"
#include <algorithm>

namespace deluge::core::rt {
namespace {


std::optional<AbsoluteTick> addTicks(AbsoluteTick tick, std::uint32_t amount) noexcept {
    if (UINT64_MAX - tick.value() < amount) return std::nullopt;
    return *AbsoluteTick::create(tick.value() + amount);
}

std::optional<MusicalPosition> musicalAt(AbsoluteTick origin, MusicalPosition musicalOrigin,
                                         AbsoluteTick at) noexcept {
    const auto elapsed = at.value() - origin.value();
    if (elapsed > UINT64_MAX - musicalOrigin.value()) return std::nullopt;
    return *MusicalPosition::create(musicalOrigin.value() + elapsed);
}

std::optional<AbsoluteTick> nextHead(AbsoluteTick origin, MusicalPosition musicalOrigin,
                                     AbsoluteTick due, std::uint32_t length) noexcept {
    auto physical = addTicks(due, length);
    if (!physical || !musicalAt(origin, musicalOrigin, *physical)) return std::nullopt;
    return physical;
}

bool identityLess(const EventIdentity& a, const EventIdentity& b) noexcept {
    if (a.note != b.note) return a.note.value() < b.note.value();
    if (a.onset != b.onset) return a.onset.value() < b.onset.value();
    if (!a.musicalOccurrence) return b.musicalOccurrence.has_value();
    return b.musicalOccurrence && a.musicalOccurrence->value() < b.musicalOccurrence->value();
}

TimedEvent makeEvent(AbsoluteTick tick, EventKind kind, const SoundingEvent& s) noexcept {
    return {tick, kind, s.identity, s.pitch, s.velocity};
}

struct RtConditionDraws final {
    bool exclusive{false};
    std::array<bool, 19> missing{};
    std::array<std::optional<bool>, 19> direct{};
    std::array<std::optional<bool>, 19> fallback{};
};

struct RtConditionScratch final {
    ConditionHistory& historyOut;
    std::vector<std::size_t>& order;
    std::vector<std::uint8_t>& passed;
};

void mergeConditionHistory(
    const RtConditionDraws& draws, AbsoluteTick tick, ConditionHistory& historyOut) noexcept {
    auto merged = draws.direct;
    for (std::size_t k = 0; k < 19; ++k) {
        if (!merged[k]) merged[k] = draws.fallback[k];
    }
    for (std::size_t k = 0; k < 19; ++k) {
        if (merged[k]) {
            historyOut[k] = HistoryOutcome{*merged[k], tick};
            const bool derives = !draws.direct[k] || !draws.exclusive;
            const auto complement = 18 - k;
            if (derives && k != 9 && !merged[complement]) {
                historyOut[complement] = HistoryOutcome{!*merged[k], tick};
            }
        }
    }
}

void resolveConditionPasses(
    std::span<const ConditionOnset> group,
    std::uint64_t repeatIndex,
    const RtConditionDraws& draws,
    const ConditionHistory& historyIn,
    std::vector<std::uint8_t>& passedScratch) noexcept {
    for (std::size_t i = 0; i < group.size(); ++i) {
        const auto& c = group[i].condition;
        if (std::holds_alternative<Always>(c)) {
            passedScratch[i] = 1u;
        } else if (const auto* iteration = std::get_if<Iteration>(&c)) {
            passedScratch[i] =
                (repeatIndex % iteration->denominator() == static_cast<unsigned>(iteration->numerator() - 1)) ? 1u : 0u;
        } else if (const auto* f = std::get_if<FreshPercent>(&c)) {
            if (!draws.exclusive) passedScratch[i] = *draws.direct[f->percent.value() / 5u - 1u] ? 1u : 0u;
        } else if (const auto* l = std::get_if<LatchedPercent>(&c)) {
            auto k = l->percent.value() / 5u - 1u;
            passedScratch[i] = (draws.missing[k] ? *draws.fallback[k] : historyIn[k]->passed) ? 1u : 0u;
        }
    }
}

std::expected<void, PlaybackError> validateAndOrderOnsets(
    std::span<const ConditionOnset> group,
    AbsoluteTick tick,
    const ConditionHistory& historyIn,
    std::span<const int> tickets,
    RtConditionScratch& scratch) {
    for (int ticket : tickets) {
        if (ticket < 0 || ticket >= 20) return std::unexpected(PlaybackError::InvalidTicket);
    }
    for (const auto& h : historyIn) {
        if (h && h->tick.value() > tick.value()) return std::unexpected(PlaybackError::InvalidConditionBatch);
    }
    scratch.order.clear();
    scratch.passed.clear();
    for (std::size_t i = 0; i < group.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            if (group[i].note == group[j].note) return std::unexpected(PlaybackError::InvalidConditionBatch);
        }
        scratch.order.push_back(i);
        scratch.passed.push_back(0);
    }
    std::sort(scratch.order.begin(), scratch.order.end(), [&](std::size_t a, std::size_t b) {
        if (group[a].lane != group[b].lane) return group[a].lane.value() < group[b].lane.value();
        return group[a].note.value() < group[b].note.value();
    });
    return {};
}

// Zero-allocation in-place equivalent of deluge::core::evaluateConditions.
// Scratch vectors must already have capacity >= group.size().
std::expected<std::size_t, PlaybackError> evaluateConditionsInPlace(
    std::span<const ConditionOnset> group,
    AbsoluteTick tick,
    std::uint64_t repeatIndex,
    const ConditionHistory& historyIn,
    std::span<const int> tickets,
    RtConditionScratch& scratch) {
    if (auto ok = validateAndOrderOnsets(group, tick, historyIn, tickets, scratch); !ok) {
        return std::unexpected(ok.error());
    }

    scratch.historyOut = historyIn;
    std::size_t ticketsConsumed = 0;
    std::array<bool, 19> fresh{};
    RtConditionDraws draws{};
    unsigned sum = 0;
    for (const auto& onset : group) {
        if (const auto* f = std::get_if<FreshPercent>(&onset.condition)) {
            auto k = f->percent.value() / 5u - 1u;
            fresh[k] = true;
            sum = std::min(21u, sum + f->percent.value() / 5u);
        }
        if (const auto* l = std::get_if<LatchedPercent>(&onset.condition)) {
            auto k = l->percent.value() / 5u - 1u;
            if (!historyIn[k] || historyIn[k]->tick == tick) draws.missing[k] = true;
        }
    }
    auto draw = [&]() -> std::optional<int> {
        return (ticketsConsumed == tickets.size()) ? std::nullopt : std::optional<int>(tickets[ticketsConsumed++]);
    };
    draws.exclusive = (sum == 20u);
    if (draws.exclusive) {
        auto ticket = draw();
        if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
        unsigned boundary = 0;
        for (auto i : scratch.order) {
            if (const auto* f = std::get_if<FreshPercent>(&group[i].condition)) {
                auto k = f->percent.value() / 5u - 1u;
                bool won = static_cast<unsigned>(*ticket) >= boundary &&
                           static_cast<unsigned>(*ticket) < boundary + f->percent.value() / 5u;
                boundary += f->percent.value() / 5u;
                scratch.passed[i] = won ? 1u : 0u;
                draws.direct[k] = draws.direct[k].value_or(false) || won;
            }
        }
    } else {
        for (std::size_t k = 0; k < 19; ++k) {
            if (fresh[k]) {
                auto ticket = draw();
                if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
                draws.direct[k] = static_cast<unsigned>(*ticket) < k + 1u;
            }
        }
    }
    for (std::size_t k = 0; k < 19; ++k) {
        if (draws.missing[k]) {
            auto ticket = draw();
            if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
            draws.fallback[k] = static_cast<unsigned>(*ticket) < k + 1u;
        }
    }
    resolveConditionPasses(group, repeatIndex, draws, historyIn, scratch.passed);
    mergeConditionHistory(draws, tick, scratch.historyOut);
    return ticketsConsumed;
}

} // namespace

RtClipPlayer::RtClipPlayer(Clip clip, ActivationId activation, AbsoluteTick origin,
                           AbsoluteTick cursor, MusicalPosition musicalOrigin, bool active,
                           ConditionHistory history, std::size_t maxSounding)
    : clip_(std::move(clip)),
      activation_(activation),
      origin_(origin),
      cursor_(cursor),
      musicalOrigin_(musicalOrigin),
      active_(active),
      history_(history),
      maxSounding_(maxSounding) {
    const std::size_t noteCount = clip_.notes().size();
    nextOnsets_.resize(noteCount);
    stagedNextOnsets_.resize(noteCount);
    sounding_.reserve(maxSounding_);
    stagedSounding_.reserve(maxSounding_);
    onsetsScratch_.reserve(noteCount);
    groupScratch_.reserve(noteCount);
    orderScratch_.reserve(noteCount);
    passedScratch_.reserve(noteCount);
}

std::expected<RtClipPlayer, PlaybackError> RtClipPlayer::create(
    const Clip& clip, ActivationId activation, AbsoluteTick origin, std::size_t maxSounding) {
    auto host = ClipPlayer::activate(clip, activation, origin);
    if (!host) return std::unexpected(host.error());
    return fromPlayer(*host, maxSounding);
}

std::expected<RtClipPlayer, PlaybackError> RtClipPlayer::fromPlayer(
    const ClipPlayer& player, std::size_t maxSounding) {
    const auto st = player.state();
    if (st.sounding.size() > maxSounding) {
        return std::unexpected(PlaybackError::SoundingLimit);
    }
    RtClipPlayer rt(player.snapshot(), st.activation, st.origin, st.cursor,
                    st.musicalOrigin, st.active, st.history, maxSounding);
    std::copy(st.nextOnsets.begin(), st.nextOnsets.end(), rt.nextOnsets_.begin());
    for (const auto& s : st.sounding) rt.sounding_.push_back(s);
    return rt;
}

void RtClipPlayer::restoreRollback(const RollbackToken& token) noexcept {
    std::swap(nextOnsets_, stagedNextOnsets_);
    std::swap(sounding_, stagedSounding_);
    cursor_ = token.cursor;
    history_ = token.history;
    active_ = token.active;
}

namespace {

std::optional<AbsoluteTick> findNextDueTick(
    std::span<const std::optional<AbsoluteTick>> nextOnsets,
    std::span<const SoundingEvent> sounding,
    AbsoluteTick end) noexcept {
    std::optional<AbsoluteTick> due;
    auto consider = [&](std::optional<AbsoluteTick> t) {
        if (t && t->value() < end.value() && (!due || t->value() < due->value())) due = t;
    };
    for (auto t : nextOnsets) consider(t);
    for (const auto& s : sounding) consider(s.release);
    return due;
}

struct OnsetEmitContext final {
    std::span<const Note> notes;
    AbsoluteTick origin;
    MusicalPosition musicalOrigin;
    ActivationId activation;
    std::uint32_t loopLen;
    std::size_t eventCap;
    std::size_t soundingCap;
    std::vector<std::optional<AbsoluteTick>>& stagedNextOnsets;
    std::vector<SoundingEvent>& stagedSounding;
    std::span<TimedEvent> eventBuffer;
    std::size_t& eventCount;
};

std::expected<void, PlaybackError> emitDueOnsetsInPlace(
    OnsetEmitContext& ctx,
    std::span<const std::size_t> onsetIndices,
    std::span<const std::uint8_t> passed,
    AbsoluteTick due) {
    for (std::size_t member = 0; member < onsetIndices.size(); ++member) {
        const auto i = onsetIndices[member];
        ctx.stagedNextOnsets[i] = nextHead(ctx.origin, ctx.musicalOrigin, due, ctx.loopLen);
        if (!passed[member]) continue;
        const auto& n = ctx.notes[i];
        std::optional<AbsoluteTick> release;
        const auto articulation = n.articulation();
        if (const auto* gate = std::get_if<FiniteGate>(&articulation)) {
            release = addTicks(due, gate->duration.value());
            if (!release || !musicalAt(ctx.origin, ctx.musicalOrigin, *release)) {
                return std::unexpected(PlaybackError::TimeOverflow);
            }
            ctx.stagedNextOnsets[i] = nextHead(ctx.origin, ctx.musicalOrigin, due, ctx.loopLen);
        } else {
            ctx.stagedNextOnsets[i] = std::nullopt;
        }
        SoundingEvent s{{ctx.activation, n.id(), due}, n.pitch(), n.velocity(), release};
        if (ctx.eventCount == ctx.eventCap) return std::unexpected(PlaybackError::EventLimit);
        if (ctx.stagedSounding.size() == ctx.soundingCap) return std::unexpected(PlaybackError::SoundingLimit);
        ctx.eventBuffer[ctx.eventCount++] = makeEvent(due, EventKind::On, s);
        ctx.stagedSounding.push_back(s);
    }
    std::sort(ctx.stagedSounding.begin(), ctx.stagedSounding.end(), [](const SoundingEvent& a, const SoundingEvent& b) {
        if (a.pitch != b.pitch) return a.pitch.value() < b.pitch.value();
        return identityLess(a.identity, b.identity);
    });
    return {};
}

} // namespace

std::expected<RtScheduleResult, PlaybackError> RtClipPlayer::scheduleInto(
    AbsoluteTick begin, AbsoluteTick end,
    std::span<const int> tickets,
    std::span<TimedEvent> eventBuffer,
    SchedulingLimits limits) {
    if (begin != cursor_ || end.value() < begin.value()) return std::unexpected(PlaybackError::InvalidWindow);
    if (!active_) return std::unexpected(PlaybackError::Stopped);
    for (int ticket : tickets) {
        if (ticket < 0 || ticket >= 20) return std::unexpected(PlaybackError::InvalidTicket);
    }
    const std::size_t soundingCap = std::min(limits.sounding, maxSounding_);
    const std::size_t eventCap = std::min(limits.events, eventBuffer.size());
    if (sounding_.size() > soundingCap) return std::unexpected(PlaybackError::SoundingLimit);
    if (begin == end) return RtScheduleResult{0, 0};
    if (!musicalAt(origin_, musicalOrigin_, end)) return std::unexpected(PlaybackError::TimeOverflow);

    std::copy(nextOnsets_.begin(), nextOnsets_.end(), stagedNextOnsets_.begin());
    stagedSounding_.clear();
    for (const auto& s : sounding_) stagedSounding_.push_back(s);
    ConditionHistory stagedHistory = history_;

    std::size_t eventCount = 0, consumed = 0, dueTicks = 0;
    const auto notes = clip_.notes();
    const auto loopLen = clip_.loopLength().value();

    for (;;) {
        const auto due = findNextDueTick(stagedNextOnsets_, stagedSounding_, end);
        if (!due) break;
        if (dueTicks == limits.dueTicks) return std::unexpected(PlaybackError::DueTickLimit);
        ++dueTicks;

        for (const auto& s : stagedSounding_) {
            if (s.release == due) {
                if (eventCount == eventCap) return std::unexpected(PlaybackError::EventLimit);
                eventBuffer[eventCount++] = makeEvent(*due, EventKind::Off, s);
            }
        }
        std::erase_if(stagedSounding_, [&](const SoundingEvent& s) { return s.release == due; });

        onsetsScratch_.clear();
        for (std::size_t i = 0; i < notes.size(); ++i) {
            if (stagedNextOnsets_[i] == due) onsetsScratch_.push_back(i);
        }
        std::sort(onsetsScratch_.begin(), onsetsScratch_.end(), [&](std::size_t a, std::size_t b) {
            if (notes[a].pitch() != notes[b].pitch()) return notes[a].pitch().value() < notes[b].pitch().value();
            return notes[a].id().value() < notes[b].id().value();
        });

        groupScratch_.clear();
        for (auto i : onsetsScratch_) groupScratch_.push_back({notes[i].pitch(), notes[i].id(), notes[i].condition()});

        ConditionHistory nextHistory{};
        const auto repeatIndex = musicalAt(origin_, musicalOrigin_, *due)->value() / loopLen;
        RtConditionScratch condScratch{nextHistory, orderScratch_, passedScratch_};
        auto eval = evaluateConditionsInPlace(
            groupScratch_, *due, repeatIndex, stagedHistory, tickets.subspan(consumed), condScratch);
        if (!eval) return std::unexpected(eval.error());
        consumed += *eval;
        stagedHistory = nextHistory;

        OnsetEmitContext emitCtx{
            notes, origin_, musicalOrigin_, activation_, loopLen,
            eventCap, soundingCap, stagedNextOnsets_, stagedSounding_, eventBuffer, eventCount};
        auto emitted = emitDueOnsetsInPlace(emitCtx, onsetsScratch_, passedScratch_, *due);
        if (!emitted) return std::unexpected(emitted.error());
    }

    std::swap(nextOnsets_, stagedNextOnsets_);
    std::swap(sounding_, stagedSounding_);
    cursor_ = end;
    history_ = stagedHistory;
    return RtScheduleResult{eventCount, consumed};
}

std::expected<std::size_t, PlaybackError> RtClipPlayer::stopInto(
    AbsoluteTick at, std::span<TimedEvent> releaseBuffer) {
    if (at != cursor_) return std::unexpected(PlaybackError::InvalidWindow);
    if (sounding_.size() > releaseBuffer.size()) return std::unexpected(PlaybackError::EventLimit);
    const std::size_t count = sounding_.size();
    for (std::size_t i = 0; i < count; ++i) {
        releaseBuffer[i] = makeEvent(at, EventKind::Off, sounding_[i]);
    }
    sounding_.clear();
    for (auto& onset : nextOnsets_) onset.reset();
    active_ = false;
    history_ = {};
    return count;
}

std::expected<void, PlaybackError> RtClipPlayer::activateInPlace(
    ActivationId newActivation, AbsoluteTick origin) {
    if (active_) {
        return std::unexpected(PlaybackError::InvalidWindow);
    }
    if (newActivation.value() <= activation_.value()) {
        return std::unexpected(PlaybackError::ActivationNotIncreasing);
    }
    const auto notes = clip_.notes();
    for (std::size_t i = 0; i < notes.size(); ++i) {
        auto onset = addTicks(origin, notes[i].onset().value());
        if (!onset) return std::unexpected(PlaybackError::TimeOverflow);
        stagedNextOnsets_[i] = onset;
    }
    std::swap(nextOnsets_, stagedNextOnsets_);
    sounding_.clear();
    stagedSounding_.clear();
    activation_ = newActivation;
    origin_ = origin;
    cursor_ = origin;
    musicalOrigin_ = *MusicalPosition::create(0);
    active_ = true;
    history_ = {};
    return {};
}

RtClipPlayer::StateSnapshot RtClipPlayer::makeSnapshotBuffer() const {
    StateSnapshot snap{activation_, origin_, cursor_, musicalOrigin_, active_, history_, {}, {}};
    snap.nextOnsets.resize(nextOnsets_.size());
    snap.sounding.reserve(maxSounding_);
    captureInto(snap);
    return snap;
}

void RtClipPlayer::captureInto(StateSnapshot& out) const noexcept {
    out.activation = activation_;
    out.origin = origin_;
    out.cursor = cursor_;
    out.musicalOrigin = musicalOrigin_;
    out.active = active_;
    out.history = history_;
    std::copy(nextOnsets_.begin(), nextOnsets_.end(), out.nextOnsets.begin());
    out.sounding.clear();
    for (const auto& s : sounding_) out.sounding.push_back(s);
}

void RtClipPlayer::restoreFrom(const StateSnapshot& in) noexcept {
    activation_ = in.activation;
    origin_ = in.origin;
    cursor_ = in.cursor;
    musicalOrigin_ = in.musicalOrigin;
    active_ = in.active;
    history_ = in.history;
    std::copy(in.nextOnsets.begin(), in.nextOnsets.end(), nextOnsets_.begin());
    sounding_.clear();
    for (const auto& s : in.sounding) sounding_.push_back(s);
}

} // namespace deluge::core::rt
