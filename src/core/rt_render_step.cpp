// SPDX-License-Identifier: GPL-3.0-or-later
#include "rt_step.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace deluge::core::rt {
namespace {

constexpr std::size_t kAbsent = std::numeric_limits<std::size_t>::max();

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
    if (voice.pitch != event.pitch || voice.velocity != event.velocity) {
        return std::unexpected(audio::RenderError::VoiceMismatch);
    }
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
        if (v.releasing) {
            level = v.releaseLevel * (1.0 - static_cast<double>(v.releaseAge + 1) / static_cast<double>(release));
        } else if (v.age < attack) {
            level = static_cast<double>(v.age + 1) / static_cast<double>(attack);
        } else if (v.age < attack + decay) {
            level = 1.0 - (1.0 - sustain) * static_cast<double>(v.age - attack + 1) / static_cast<double>(decay);
        } else {
            level = sustain;
        }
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

struct RtStepFriend final {
    static RtClipPlayer::RollbackToken capture(const RtClipPlayer& player) noexcept {
        return player.captureRollback();
    }
    static void restore(RtClipPlayer& player, const RtClipPlayer::RollbackToken& token) noexcept {
        player.restoreRollback(token);
    }
};

std::expected<std::size_t, SampleClockError> mapSampleEventsInto(
    const SampleClock& clock,
    std::span<const TimedEvent> events,
    std::span<SampleEvent> outputBuffer) {
    if (events.size() > outputBuffer.size()) return std::unexpected(SampleClockError::EventLimit);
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
    : rate_(rate), patch_(patch), cursor_(origin), maxVoices_(maxVoices), maxEventsPerBlock_(maxEventsPerBlock) {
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
    const RtStepParams& params,
    RtStepBuffers buffers) {
    const auto rollbackToken = RtStepFriend::capture(player);
    const bool willSwap = (params.tickBegin != params.tickEnd);

    auto scheduled = player.scheduleInto(
        params.tickBegin, params.tickEnd, params.tickets, buffers.timedEvents, params.schedLimits);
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
    auto rendered = renderer.renderInto(
        params.frameBegin, params.frameEnd, sampleSlice, buffers.monoAudio, params.renderLimits);
    if (!rendered) {
        if (willSwap) RtStepFriend::restore(player, rollbackToken);
        return std::unexpected(RtStepError{RtStepErrorKind::Render, rendered.error()});
    }

    return RtStepResult{scheduled->eventCount, *mapped, *rendered, scheduled->ticketsConsumed};
}

} // namespace deluge::core::rt
