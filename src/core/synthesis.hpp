// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "sample_clock.hpp"

namespace deluge::core::audio {
struct AttackFramesTag;
struct DecayFramesTag;
struct ReleaseFramesTag;
struct SustainMilliTag;
struct MasterGainMilliTag;
using AttackFrames = CheckedValue<AttackFramesTag, std::uint32_t, 0, UINT32_MAX>;
using DecayFrames = CheckedValue<DecayFramesTag, std::uint32_t, 0, UINT32_MAX>;
using ReleaseFrames = CheckedValue<ReleaseFramesTag, std::uint32_t, 0, UINT32_MAX>;
using SustainMilli = CheckedValue<SustainMilliTag, std::uint16_t, 0, 1000>;
using MasterGainMilli = CheckedValue<MasterGainMilliTag, std::uint16_t, 0, 1000>;
class SinePatch final {
public:
    SinePatch(AttackFrames a, DecayFrames d, SustainMilli s, ReleaseFrames r, MasterGainMilli g)
        : attack_(a), decay_(d), sustain_(s), release_(r), gain_(g) {}
    AttackFrames attack() const { return attack_; }
    DecayFrames decay() const { return decay_; }
    SustainMilli sustain() const { return sustain_; }
    ReleaseFrames release() const { return release_; }
    MasterGainMilli gain() const { return gain_; }
    bool operator==(const SinePatch&) const = default;
private:
    AttackFrames attack_;
    DecayFrames decay_;
    SustainMilli sustain_;
    ReleaseFrames release_;
    MasterGainMilli gain_;
};
struct Voice final {
    EventIdentity identity;
    Pitch pitch;
    Velocity velocity;
    double phaseCycles;
    double phaseStep;
    std::uint64_t age;
    double lastLevel;
    bool releasing;
    std::uint64_t releaseAge;
    double releaseLevel;
    bool operator==(const Voice&) const = default;
};
struct RenderLimits final { std::size_t frames, voices, events; };
enum class RenderError {
    InvalidWindow, FrameLimit, VoiceLimit, EventLimit, InvalidEvent,
    DuplicateVoice, UnsupportedPitch, UnknownVoice, VoiceMismatch, DuplicateOff
};
class Renderer;
struct RenderedBlock;
std::expected<RenderedBlock, RenderError> renderBlock(
    const Renderer&, SampleFrame begin, SampleFrame end, std::span<const SampleEvent>, RenderLimits);
// Only empty construction is public. Inspection cannot mutate private voice ownership.
class Renderer final {
public:
    static Renderer empty(SampleRate rate, SinePatch patch, SampleFrame origin) { return Renderer(rate, patch, origin); }
    SampleRate rate() const { return rate_; }
    const SinePatch& patch() const & { return patch_; }
    const SinePatch& patch() const && = delete;
    SampleFrame cursor() const { return cursor_; }
    std::span<const Voice> voices() const & { return voices_; }
    std::span<const Voice> voices() const && = delete;
    bool operator==(const Renderer&) const = default;
private:
    Renderer(SampleRate rate, SinePatch patch, SampleFrame origin) : rate_(rate), patch_(patch), cursor_(origin) {}
    SampleRate rate_;
    SinePatch patch_;
    SampleFrame cursor_;
    std::vector<Voice> voices_;
    friend std::expected<RenderedBlock, RenderError> renderBlock(
        const Renderer&, SampleFrame, SampleFrame, std::span<const SampleEvent>, RenderLimits);
};
struct RenderedBlock final {
    Renderer proposed;
    std::vector<float> mono;
    bool operator==(const RenderedBlock&) const = default;
};
// Allocating offline proposal, never a sink transaction. Limits precede copying;
// all event time/order/kind validation precedes event interpretation. Interpretation
// errors follow original input order; On: duplicate -> pitch -> capacity;
// Off: unknown -> mismatch -> duplicate. Exceptions propagate with inputs intact.
// Fixed-width radix identity indexing plus constant-time indexed unlink/reuse
// preserves active order: O(frames*voices+events), with entry/copy work O(voices).
// Transient indexing/voice storage allocates and is finite-input-sized, not RT.
// Phase/envelope math uses double, PCM float.
std::expected<RenderedBlock, RenderError> renderBlock(
    const Renderer&, SampleFrame begin, SampleFrame end, std::span<const SampleEvent>, RenderLimits);
} // namespace deluge::core::audio
