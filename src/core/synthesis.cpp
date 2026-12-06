// SPDX-License-Identifier: GPL-3.0-or-later
#include "synthesis.hpp"
#include <algorithm>
#include <cmath>

namespace deluge::core::audio {
namespace {
constexpr std::size_t absent = SIZE_MAX;
// Explicit fields, not object bytes: optional zero differs from absent. Fixed
// 29-byte keys make all radix passes worst-case linear, independent of values.
using IdentityKey = std::array<unsigned char, 29>;
IdentityKey key(const EventIdentity& id) {
    IdentityKey result{};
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
struct IdentityEntry { IdentityKey key; std::size_t input; };
// Returns dense identity groups in original current-voice then event order.
std::vector<std::size_t> identityGroups(std::span<const Voice> voices,
                                      std::span<const SampleEvent> events) {
    std::vector<IdentityEntry> entries;
    // Two separate loops avoid unchecked addition of input container sizes.
    for (const auto& voice : voices) entries.push_back({key(voice.identity), entries.size()});
    for (const auto& event : events) entries.push_back({key(event.identity), entries.size()});
    std::vector<IdentityEntry> scratch(entries.size());
    for (std::size_t byte = 0; byte < IdentityKey{}.size(); ++byte) {
        std::array<std::size_t, 256> positions{};
        for (const auto& entry : entries) ++positions[entry.key[byte]];
        std::size_t total = 0;
        for (auto& position : positions) {
            const auto count = position;
            position = total;
            total += count;
        }
        for (const auto& entry : entries) scratch[positions[entry.key[byte]]++] = entry;
        entries.swap(scratch);
    }
    std::vector<std::size_t> groups(entries.size());
    std::size_t group = 0;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (i != 0 && entries[i].key != entries[i - 1].key) ++group;
        groups[entries[i].input] = group;
    }
    return groups;
}
struct ActiveVoice {
    Voice voice;
    std::size_t group, previous, next;
};
struct ActivePool final {
    std::vector<std::size_t> slots;
    std::vector<ActiveVoice> active;
    std::size_t head{absent}, tail{absent}, free{absent}, live{0};

    explicit ActivePool(std::size_t groupCount) : slots(groupCount, absent) {}

    void add(Voice voice, std::size_t group) {
        std::size_t slot;
        if (free != absent) {
            slot = free;
            free = active[slot].next;
            active[slot] = {voice, group, tail, absent};
        } else {
            slot = active.size();
            active.push_back({voice, group, tail, absent});
        }
        if (tail == absent) head = slot;
        else active[tail].next = slot;
        tail = slot;
        slots[group] = slot;
        ++live;
    }

    void retire(std::size_t slot) {
        auto& node = active[slot];
        if (node.previous == absent) head = node.next;
        else active[node.previous].next = node.next;
        if (node.next == absent) tail = node.previous;
        else active[node.next].previous = node.previous;
        slots[node.group] = absent;
        node.next = free;
        free = slot;
        --live;
    }
};

std::expected<void, RenderError> applySynthesisEvent(
    ActivePool& pool, const SampleEvent& event, std::size_t group,
    std::uint32_t sampleRate, std::uint64_t release, std::size_t maxVoices) {
    const auto slot = pool.slots[group];
    if (event.kind == EventKind::On) {
        if (slot != absent) return std::unexpected(RenderError::DuplicateVoice);
        const auto pitch = event.pitch.value();
        if (pitch < 0 || pitch > 127) return std::unexpected(RenderError::UnsupportedPitch);
        const double hz = 440.0 * std::exp2((pitch - 69) / 12.0);
        if (hz >= sampleRate / 2.0) return std::unexpected(RenderError::UnsupportedPitch);
        if (pool.live >= maxVoices) return std::unexpected(RenderError::VoiceLimit);
        pool.add({event.identity, event.pitch, event.velocity, 0.0, hz / sampleRate, 0, 0.0, false, 0, 0.0}, group);
        return {};
    }
    if (slot == absent) return std::unexpected(RenderError::UnknownVoice);
    auto& voice = pool.active[slot].voice;
    if (voice.pitch != event.pitch || voice.velocity != event.velocity) {
        return std::unexpected(RenderError::VoiceMismatch);
    }
    if (voice.releasing) return std::unexpected(RenderError::DuplicateOff);
    if (release == 0 || voice.lastLevel == 0.0) pool.retire(slot);
    else {
        voice.releasing = true;
        voice.releaseAge = 0;
        voice.releaseLevel = voice.lastLevel;
    }
    return {};
}

double stepSynthesisVoices(
    ActivePool& pool, std::uint64_t attack, std::uint64_t decay,
    std::uint64_t release, double sustain) {
    double mixed = 0.0;
    for (auto slot = pool.head; slot != absent;) {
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
std::expected<RenderedBlock, RenderError> renderBlock(
    const Renderer& current, SampleFrame begin, SampleFrame end,
    std::span<const SampleEvent> events, RenderLimits limits) {
    if (begin != current.cursor_ || end.value() < begin.value()) return std::unexpected(RenderError::InvalidWindow);
    const auto count = end.value() - begin.value();
    if (!std::in_range<std::size_t>(count) || count > limits.frames) return std::unexpected(RenderError::FrameLimit);
    if (current.voices_.size() > limits.voices) return std::unexpected(RenderError::VoiceLimit);
    if (events.size() > limits.events) return std::unexpected(RenderError::EventLimit);
    auto previous = begin.value();
    for (const auto& event : events) {
        const auto t = event.frame.value();
        if (t < previous || t < begin.value() || t >= end.value() ||
            (event.kind != EventKind::On && event.kind != EventKind::Off)) {
            return std::unexpected(RenderError::InvalidEvent);
        }
        previous = t;
    }
    RenderedBlock result{current, std::vector<float>(static_cast<std::size_t>(count), 0.0F)};
    if (count == 0) return result;

    const auto groups = identityGroups(current.voices_, events);
    ActivePool pool(groups.size());
    for (std::size_t i = 0; i < current.voices_.size(); ++i) pool.add(current.voices_[i], groups[i]);

    const auto& patch = current.patch_;
    const std::uint64_t attack = patch.attack().value(), decay = patch.decay().value(), release = patch.release().value();
    const double sustain = patch.sustain().value() / 1000.0;
    std::size_t next = 0;
    for (std::size_t sample = 0; sample < result.mono.size(); ++sample) {
        const auto frame = begin.value() + sample;
        while (next < events.size() && events[next].frame.value() == frame) {
            const auto group = groups[current.voices_.size() + next];
            if (auto ok = applySynthesisEvent(pool, events[next++], group, current.rate_.value(), release, limits.voices); !ok) {
                return std::unexpected(ok.error());
            }
        }
        const double mixed = stepSynthesisVoices(pool, attack, decay, release, sustain);
        result.mono[sample] = static_cast<float>(std::clamp(mixed * (patch.gain().value() / 1000.0), -1.0, 1.0));
    }

    auto& voices = result.proposed.voices_;
    voices.clear();
    for (auto slot = pool.head; slot != absent; slot = pool.active[slot].next) voices.push_back(pool.active[slot].voice);
    result.proposed.cursor_ = end;
    return result;
}
} // namespace deluge::core::audio
