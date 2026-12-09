// SPDX-License-Identifier: GPL-3.0-or-later
#include "rt_step.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace deluge::core::rt {
namespace {

constexpr std::size_t kAbsent = std::numeric_limits<std::size_t>::max();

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

void mergeConditionHistory(
    const std::array<std::optional<bool>, 19>& direct,
    const std::array<std::optional<bool>, 19>& fallback,
    bool exclusive,
    AbsoluteTick tick,
    ConditionHistory& historyOut) noexcept {
    auto merged = direct;
    for (std::size_t k = 0; k < 19; ++k) {
        if (!merged[k]) merged[k] = fallback[k];
    }
    for (std::size_t k = 0; k < 19; ++k) {
        if (merged[k]) {
            historyOut[k] = HistoryOutcome{*merged[k], tick};
            const bool derives = !direct[k] || !exclusive;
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
    bool exclusive,
    const std::array<bool, 19>& missing,
    const std::array<std::optional<bool>, 19>& direct,
    const std::array<std::optional<bool>, 19>& fallback,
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
            if (!exclusive) passedScratch[i] = *direct[f->percent.value() / 5u - 1u] ? 1u : 0u;
        } else if (const auto* l = std::get_if<LatchedPercent>(&c)) {
            auto k = l->percent.value() / 5u - 1u;
            passedScratch[i] = (missing[k] ? *fallback[k] : historyIn[k]->passed) ? 1u : 0u;
        }
    }
}

// Zero-allocation in-place equivalent of deluge::core::evaluateConditions.
// Scratch vectors must already have capacity >= group.size().
std::expected<std::size_t, PlaybackError> evaluateConditionsInPlace(
    std::span<const ConditionOnset> group,
    AbsoluteTick tick,
    std::uint64_t repeatIndex,
    const ConditionHistory& historyIn,
    ConditionHistory& historyOut,
    std::span<const int> tickets,
    std::vector<std::size_t>& orderScratch,
    std::vector<std::uint8_t>& passedScratch) {
    for (int ticket : tickets) {
        if (ticket < 0 || ticket >= 20) return std::unexpected(PlaybackError::InvalidTicket);
    }
    for (const auto& h : historyIn) {
        if (h && h->tick.value() > tick.value()) return std::unexpected(PlaybackError::InvalidConditionBatch);
    }
    orderScratch.clear();
    passedScratch.clear();
    for (std::size_t i = 0; i < group.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            if (group[i].note == group[j].note) return std::unexpected(PlaybackError::InvalidConditionBatch);
        }
        orderScratch.push_back(i);
        passedScratch.push_back(0);
    }
    std::sort(orderScratch.begin(), orderScratch.end(), [&](std::size_t a, std::size_t b) {
        if (group[a].lane != group[b].lane) return group[a].lane.value() < group[b].lane.value();
        return group[a].note.value() < group[b].note.value();
    });

    historyOut = historyIn;
    std::size_t ticketsConsumed = 0;
    std::array<bool, 19> fresh{}, missing{};
    std::array<std::optional<bool>, 19> direct{}, fallback{};
    unsigned sum = 0;
    for (const auto& onset : group) {
        if (const auto* f = std::get_if<FreshPercent>(&onset.condition)) {
            auto k = f->percent.value() / 5u - 1u;
            fresh[k] = true;
            sum = std::min(21u, sum + f->percent.value() / 5u);
        }
        if (const auto* l = std::get_if<LatchedPercent>(&onset.condition)) {
            auto k = l->percent.value() / 5u - 1u;
            if (!historyIn[k] || historyIn[k]->tick == tick) missing[k] = true;
        }
    }
    auto draw = [&]() -> std::optional<int> {
        return (ticketsConsumed == tickets.size()) ? std::nullopt : std::optional<int>(tickets[ticketsConsumed++]);
    };
    const bool exclusive = sum == 20;
    if (exclusive) {
        auto ticket = draw();
        if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
        unsigned boundary = 0;
        for (auto i : orderScratch) {
            if (const auto* f = std::get_if<FreshPercent>(&group[i].condition)) {
                auto k = f->percent.value() / 5u - 1u;
                bool won = static_cast<unsigned>(*ticket) >= boundary &&
                           static_cast<unsigned>(*ticket) < boundary + f->percent.value() / 5u;
                boundary += f->percent.value() / 5u;
                passedScratch[i] = won ? 1u : 0u;
                direct[k] = direct[k].value_or(false) || won;
            }
        }
    } else {
        for (std::size_t k = 0; k < 19; ++k) {
            if (fresh[k]) {
                auto ticket = draw();
                if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
                direct[k] = static_cast<unsigned>(*ticket) < k + 1;
            }
        }
    }
    for (std::size_t k = 0; k < 19; ++k) {
        if (missing[k]) {
            auto ticket = draw();
            if (!ticket) return std::unexpected(PlaybackError::InsufficientTickets);
            fallback[k] = static_cast<unsigned>(*ticket) < k + 1;
        }
    }
    resolveConditionPasses(group, repeatIndex, exclusive, missing, direct, fallback, historyIn, passedScratch);
    mergeConditionHistory(direct, fallback, exclusive, tick, historyOut);
    return ticketsConsumed;
}

std::array<unsigned char, 29> makeIdentityKey(const EventIdentity& id) noexcept {
    std::array<unsigned char, 29> result{};
    std::size_t offset = 0;
    const auto append = [&](std::uint64_t value, unsigned bytes) {
        for (unsigned i = 0; i < bytes; ++i) {
            result[offset++] = static_cast<unsigned char>(value & 255U);
            value >>= 8;
        }
    };
    append(id.activation.value(), 8);
    append(id.note.value(), 4);
    append(id.onset.value(), 8);
    append(id.musicalOccurrence.has_value() ? 1U : 0U, 1);
    append(id.musicalOccurrence ? id.musicalOccurrence->value() : 0U, 8);
    return result;
}

} // namespace

struct RtStepFriend final {
    static RtClipPlayer::RollbackToken capture(const RtClipPlayer& player) noexcept {
        return player.captureRollback();
    }
    static void restore(RtClipPlayer& player, const RtClipPlayer::RollbackToken& token) noexcept {
        player.restoreRollback(token);
    }
};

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
        auto eval = evaluateConditionsInPlace(
            groupScratch_, *due, repeatIndex, stagedHistory, nextHistory,
            tickets.subspan(consumed), orderScratch_, passedScratch_);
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

std::expected<std::size_t, SampleClockError> mapSampleEventsInto(
    const SampleClock& clock,
    std::span<const TimedEvent> events,
    std::span<SampleEvent> outputBuffer) {
    if (events.size() > outputBuffer.size()) {
        return std::unexpected(SampleClockError::EventLimit);
    }
    std::optional<AbsoluteTick> previous;
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& event = events[i];
        if ((previous && event.tick.value() < previous->value()) ||
            (event.kind != EventKind::On && event.kind != EventKind::Off) ||
            (event.kind == EventKind::On && event.identity.onset != event.tick) ||
            (event.kind == EventKind::Off && event.identity.onset.value() > event.tick.value())) {
            return std::unexpected(SampleClockError::InvalidEvent);
        }
        auto frame = clock.map(event.tick);
        if (!frame) return std::unexpected(frame.error());
        outputBuffer[i] = SampleEvent{*frame, event.kind, event.identity, event.pitch, event.velocity};
        previous = event.tick;
    }
    return events.size();
}

RtRenderer::RtRenderer(SampleRate rate, audio::SinePatch patch, SampleFrame origin,
                       std::size_t maxVoices, std::size_t maxEventsPerBlock)
    : rate_(rate),
      patch_(patch),
      cursor_(origin),
      maxVoices_(maxVoices),
      maxEventsPerBlock_(maxEventsPerBlock) {
    const std::size_t totalEntries = maxVoices_ + maxEventsPerBlock_;
    voices_.reserve(maxVoices_);
    entriesScratch_.reserve(totalEntries);
    radixScratch_.reserve(totalEntries);
    groupsScratch_.reserve(totalEntries);
    slotsScratch_.reserve(totalEntries);
    activeScratch_.reserve(totalEntries);
}

std::expected<RtRenderer, audio::RenderError> RtRenderer::create(
    SampleRate rate, audio::SinePatch patch, SampleFrame origin,
    std::size_t maxVoices, std::size_t maxEventsPerBlock) {
    if (maxVoices > std::numeric_limits<std::size_t>::max() - maxEventsPerBlock) {
        return std::unexpected(audio::RenderError::VoiceLimit);
    }
    return RtRenderer(rate, patch, origin, maxVoices, maxEventsPerBlock);
}

namespace {

template <typename EntryVec>
void buildDenseIdentityGroups(
    std::span<const audio::Voice> voices,
    std::span<const SampleEvent> events,
    EntryVec& entriesScratch,
    EntryVec& radixScratch,
    std::vector<std::size_t>& groupsScratch) noexcept {
    entriesScratch.clear();
    for (const auto& voice : voices) entriesScratch.push_back({makeIdentityKey(voice.identity), entriesScratch.size()});
    for (const auto& event : events) entriesScratch.push_back({makeIdentityKey(event.identity), entriesScratch.size()});
    const std::size_t total = entriesScratch.size();
    radixScratch.resize(total);
    for (std::size_t byte = 0; byte < entriesScratch[0].key.size(); ++byte) {
        std::array<std::size_t, 256> positions{};
        for (const auto& entry : entriesScratch) ++positions[entry.key[byte]];
        std::size_t running = 0;
        for (auto& position : positions) {
            const auto c = position;
            position = running;
            running += c;
        }
        for (const auto& entry : entriesScratch) radixScratch[positions[entry.key[byte]]++] = entry;
        entriesScratch.swap(radixScratch);
    }
    groupsScratch.resize(total);
    std::size_t groupId = 0;
    for (std::size_t i = 0; i < total; ++i) {
        if (i != 0 && entriesScratch[i].key != entriesScratch[i - 1].key) ++groupId;
        groupsScratch[entriesScratch[i].input] = groupId;
    }
}

template <typename ActiveVec>
struct RtActivePoolView final {
    ActiveVec& active;
    std::vector<std::size_t>& slots;
    std::size_t head{kAbsent}, tail{kAbsent}, freeHead{kAbsent}, live{0};

    void add(audio::Voice voice, std::size_t group) noexcept {
        std::size_t slot;
        if (freeHead != kAbsent) {
            slot = freeHead;
            freeHead = active[slot].next;
            active[slot] = {voice, group, tail, kAbsent};
        } else {
            slot = active.size();
            active.push_back({voice, group, tail, kAbsent});
        }
        if (tail == kAbsent) head = slot;
        else active[tail].next = slot;
        tail = slot;
        slots[group] = slot;
        ++live;
    }

    void retire(std::size_t slot) noexcept {
        auto& node = active[slot];
        if (node.previous == kAbsent) head = node.next;
        else active[node.previous].next = node.next;
        if (node.next == kAbsent) tail = node.previous;
        else active[node.next].previous = node.previous;
        slots[node.group] = kAbsent;
        node.next = freeHead;
        freeHead = slot;
        --live;
    }
};

template <typename ActiveVec>
std::expected<void, audio::RenderError> applyRtRenderEvent(
    RtActivePoolView<ActiveVec>& pool, const SampleEvent& event, std::size_t group,
    double rateHz, std::uint64_t release, std::size_t voiceCap) noexcept {
    const auto slot = pool.slots[group];
    if (event.kind == EventKind::On) {
        if (slot != kAbsent) return std::unexpected(audio::RenderError::DuplicateVoice);
        const auto pitch = event.pitch.value();
        if (pitch < 0 || pitch > 127) return std::unexpected(audio::RenderError::UnsupportedPitch);
        const double hz = 440.0 * std::exp2((pitch - 69) / 12.0);
        if (hz >= rateHz / 2.0) return std::unexpected(audio::RenderError::UnsupportedPitch);
        if (pool.live >= voiceCap) return std::unexpected(audio::RenderError::VoiceLimit);
        pool.add({event.identity, event.pitch, event.velocity, 0.0, hz / rateHz, 0, 0.0, false, 0, 0.0}, group);
        return {};
    }
    if (slot == kAbsent) return std::unexpected(audio::RenderError::UnknownVoice);
    auto& voice = pool.active[slot].voice;
    if (voice.pitch != event.pitch || voice.velocity != event.velocity) return std::unexpected(audio::RenderError::VoiceMismatch);
    if (voice.releasing) return std::unexpected(audio::RenderError::DuplicateOff);
    if (release == 0 || voice.lastLevel == 0.0) {
        pool.retire(slot);
    } else {
        voice.releasing = true;
        voice.releaseAge = 0;
        voice.releaseLevel = voice.lastLevel;
    }
    return {};
}

template <typename ActiveVec>
double stepRtVoicesSample(
    RtActivePoolView<ActiveVec>& pool,
    std::uint64_t attack, std::uint64_t decay, std::uint64_t release, double sustain) noexcept {
    double mixed = 0.0;
    for (auto slot = pool.head; slot != kAbsent;) {
        auto& node = pool.active[slot];
        const auto following = node.next;
        auto& v = node.voice;
        double level;
        if (v.releasing) level = v.releaseLevel * (1.0 - static_cast<double>(v.releaseAge + 1) / static_cast<double>(release));
        else if (v.age < attack) level = static_cast<double>(v.age + 1) / static_cast<double>(attack);
        else if (v.age < attack + decay) level = 1.0 - (1.0 - sustain) * static_cast<double>(v.age - attack + 1) / static_cast<double>(decay);
        else level = sustain;
        mixed += std::sin(6.283185307179586476925286766559 * v.phaseCycles) * level * (v.velocity.value() / 127.0);
        v.lastLevel = level;
        v.phaseCycles += v.phaseStep;
        v.phaseCycles -= std::floor(v.phaseCycles);
        ++v.age;
        if (v.releasing && ++v.releaseAge == release) pool.retire(slot);
        slot = following;
    }
    return mixed;
}

} // namespace

std::expected<std::size_t, audio::RenderError> RtRenderer::renderInto(
    SampleFrame begin, SampleFrame end,
    std::span<const SampleEvent> events,
    std::span<float> monoBuffer,
    audio::RenderLimits limits) {
    if (begin != cursor_ || end.value() < begin.value()) return std::unexpected(audio::RenderError::InvalidWindow);
    const auto count = end.value() - begin.value();
    const std::size_t frameCap = std::min(limits.frames, monoBuffer.size());
    if (!std::in_range<std::size_t>(count) || static_cast<std::size_t>(count) > frameCap) {
        return std::unexpected(audio::RenderError::FrameLimit);
    }
    const std::size_t voiceCap = std::min(limits.voices, maxVoices_);
    if (voices_.size() > voiceCap) return std::unexpected(audio::RenderError::VoiceLimit);
    const std::size_t eventCap = std::min(limits.events, maxEventsPerBlock_);
    if (events.size() > eventCap) return std::unexpected(audio::RenderError::EventLimit);

    auto previous = begin.value();
    for (const auto& event : events) {
        const auto t = event.frame.value();
        if (t < previous || t < begin.value() || t >= end.value() ||
            (event.kind != EventKind::On && event.kind != EventKind::Off)) {
            return std::unexpected(audio::RenderError::InvalidEvent);
        }
        previous = t;
    }
    const auto sampleCount = static_cast<std::size_t>(count);
    if (sampleCount == 0) return 0;

    if (!voices_.empty() || !events.empty()) {
        buildDenseIdentityGroups(voices_, events, entriesScratch_, radixScratch_, groupsScratch_);
    } else {
        groupsScratch_.clear();
    }
    slotsScratch_.assign(groupsScratch_.size(), kAbsent);
    activeScratch_.clear();
    RtActivePoolView pool{activeScratch_, slotsScratch_};
    for (std::size_t i = 0; i < voices_.size(); ++i) pool.add(voices_[i], groupsScratch_[i]);

    const std::uint64_t attack = patch_.attack().value(), decay = patch_.decay().value(), release = patch_.release().value();
    const double sustain = patch_.sustain().value() / 1000.0;
    const double masterGain = patch_.gain().value() / 1000.0;
    const double rateHz = static_cast<double>(rate_.value());

    std::size_t nextEvent = 0;
    for (std::size_t sample = 0; sample < sampleCount; ++sample) {
        const auto frame = begin.value() + sample;
        while (nextEvent < events.size() && events[nextEvent].frame.value() == frame) {
            const auto group = groupsScratch_[voices_.size() + nextEvent];
            if (auto ok = applyRtRenderEvent(pool, events[nextEvent++], group, rateHz, release, voiceCap); !ok) {
                return std::unexpected(ok.error());
            }
        }
        const double mixed = stepRtVoicesSample(pool, attack, decay, release, sustain);
        monoBuffer[sample] = static_cast<float>(std::clamp(mixed * masterGain, -1.0, 1.0));
    }

    voices_.clear();
    for (auto slot = pool.head; slot != kAbsent; slot = activeScratch_[slot].next) {
        voices_.push_back(activeScratch_[slot].voice);
    }
    cursor_ = end;
    return sampleCount;
}

std::expected<RtStepResult, RtStepError> stepAudioBlock(
    RtClipPlayer& player,
    const SampleClock& clock,
    RtRenderer& renderer,
    AbsoluteTick tickBegin,
    AbsoluteTick tickEnd,
    SampleFrame frameBegin,
    SampleFrame frameEnd,
    std::span<const int> tickets,
    SchedulingLimits schedLimits,
    audio::RenderLimits renderLimits,
    RtStepBuffers buffers) {
    const auto rollbackToken = RtStepFriend::capture(player);
    const bool willSwap = (tickBegin != tickEnd);

    auto scheduled = player.scheduleInto(tickBegin, tickEnd, tickets, buffers.timedEvents, schedLimits);
    if (!scheduled) {
        return std::unexpected(RtStepError{RtStepErrorKind::Playback, scheduled.error()});
    }

    const auto timedSlice = buffers.timedEvents.subspan(0, scheduled->eventCount);
    auto mapped = mapSampleEventsInto(clock, timedSlice, buffers.sampleEvents);
    if (!mapped) {
        if (willSwap) RtStepFriend::restore(player, rollbackToken);
        return std::unexpected(RtStepError{RtStepErrorKind::SampleClock, mapped.error()});
    }

    const auto sampleSlice = buffers.sampleEvents.subspan(0, *mapped);
    auto rendered = renderer.renderInto(frameBegin, frameEnd, sampleSlice, buffers.monoAudio, renderLimits);
    if (!rendered) {
        if (willSwap) RtStepFriend::restore(player, rollbackToken);
        return std::unexpected(RtStepError{RtStepErrorKind::Render, rendered.error()});
    }

    return RtStepResult{scheduled->eventCount, *mapped, *rendered, scheduled->ticketsConsumed};
}

} // namespace deluge::core::rt
