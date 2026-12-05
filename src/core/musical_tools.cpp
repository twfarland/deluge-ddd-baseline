// SPDX-License-Identifier: GPL-3.0-or-later
#include "musical_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace deluge::core {

namespace {

std::uint32_t wrapPosition(std::uint32_t pos, std::int64_t delta, std::uint32_t loopLen) noexcept {
    const std::int64_t mod = static_cast<std::int64_t>(loopLen);
    std::int64_t rem = (static_cast<std::int64_t>(pos) + (delta % mod)) % mod;
    if (rem < 0) {
        rem += mod;
    }
    return static_cast<std::uint32_t>(rem);
}

bool inWrappedHalfOpen(std::uint32_t pos, std::uint32_t begin, std::uint32_t span, std::uint32_t loopLen) noexcept {
    if (span >= loopLen) {
        return true;
    }
    const std::uint64_t end = static_cast<std::uint64_t>(begin) + static_cast<std::uint64_t>(span);
    if (end <= static_cast<std::uint64_t>(loopLen)) {
        return pos >= begin && static_cast<std::uint64_t>(pos) < end;
    }
    const std::uint64_t wrappedEnd = end - static_cast<std::uint64_t>(loopLen);
    return pos >= begin || static_cast<std::uint64_t>(pos) < wrappedEnd;
}

} // namespace

// ============================================================================
// CORE-005: Horizontal Clip Shift / Wrap
// ============================================================================

std::expected<ClipShiftChangeSet, MusicalToolError> shiftClipHorizontal(
    const Clip& clip, std::int64_t stepTicks) {
    const std::uint32_t loopLen = clip.loopLength().value();
    std::vector<Note> shifted;
    shifted.reserve(clip.notes().size());

    for (const auto& note : clip.notes()) {
        // SustainedLoop drones span the entire loop continuously (invariant: onset == 0).
        const std::uint32_t newPosVal = std::holds_alternative<SustainedLoop>(note.articulation())
                                            ? 0U
                                            : wrapPosition(note.onset().value(), stepTicks, loopLen);
        auto newPos = TickPosition::create(newPosVal);
        if (!newPos) {
            return std::unexpected(MusicalToolError::DomainValidationFailed);
        }
        auto newNote = Note::create(
            note.id(), *newPos, note.pitch(), note.velocity(), note.articulation(), note.condition());
        if (!newNote) {
            return std::unexpected(MusicalToolError::DomainValidationFailed);
        }
        shifted.push_back(*newNote);
    }

    auto afterClip = Clip::create(clip.id(), clip.loopLength(), shifted);
    if (!afterClip) {
        return std::unexpected(MusicalToolError::DomainValidationFailed);
    }
    return ClipShiftChangeSet{clip, std::move(*afterClip), stepTicks};
}

// ============================================================================
// CORE-010: Automation Lanes & Reversible Region Edits
// ============================================================================

std::expected<AutomationLane, MusicalToolError> AutomationLane::create(
    AutomationParamId param,
    TickDuration loopLength,
    std::span<const AutomationNode> nodes) {
    if (!isAutomatableParam(param)) {
        return std::unexpected(MusicalToolError::NonAutomatableParameter);
    }
    std::vector<AutomationNode> sorted(nodes.begin(), nodes.end());
    for (const auto& n : sorted) {
        if (n.position.value() >= loopLength.value()) {
            return std::unexpected(MusicalToolError::PositionOutOfRange);
        }
    }
    std::sort(sorted.begin(), sorted.end(), [](const AutomationNode& a, const AutomationNode& b) {
        return a.position.value() < b.position.value();
    });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i].position == sorted[i - 1].position) {
            return std::unexpected(MusicalToolError::DuplicateNodePosition);
        }
    }
    return AutomationLane(param, loopLength, std::move(sorted));
}

std::expected<AutomationChangeSet, MusicalToolError> deleteAutomationRegion(
    const AutomationLane& lane, TickPosition begin, TickPosition end) {
    if (end.value() < begin.value() || end.value() > lane.loopLength().value()) {
        return std::unexpected(MusicalToolError::InvalidRegion);
    }
    std::vector<AutomationNode> kept;
    kept.reserve(lane.nodes().size());
    for (const auto& n : lane.nodes()) {
        if (n.position.value() < begin.value() || n.position.value() >= end.value()) {
            kept.push_back(n);
        }
    }
    auto after = AutomationLane::create(lane.param(), lane.loopLength(), kept);
    if (!after) {
        return std::unexpected(after.error());
    }
    return AutomationChangeSet{lane, std::move(*after)};
}

std::expected<AutomationClipboard, MusicalToolError> copyAutomationRegion(
    const AutomationLane& lane, TickPosition begin, TickPosition end) {
    if (end.value() <= begin.value() || end.value() > lane.loopLength().value()) {
        return std::unexpected(MusicalToolError::InvalidRegion);
    }
    auto span = TickDuration::create(end.value() - begin.value());
    if (!span) {
        return std::unexpected(MusicalToolError::InvalidRegion);
    }
    std::vector<AutomationNode> rel;
    for (const auto& n : lane.nodes()) {
        if (n.position.value() >= begin.value() && n.position.value() < end.value()) {
            auto relPos = TickPosition::create(n.position.value() - begin.value());
            if (!relPos) {
                return std::unexpected(MusicalToolError::InvalidRegion);
            }
            rel.push_back(AutomationNode{*relPos, n.value, n.interpolated});
        }
    }
    return AutomationClipboard{lane.param(), *span, std::move(rel)};
}

std::expected<AutomationChangeSet, MusicalToolError> pasteAutomationRegion(
    const AutomationLane& lane, const AutomationClipboard& clipboard, TickPosition target) {
    if (!isAutomatableParam(clipboard.param) || clipboard.param != lane.param()) {
        return std::unexpected(MusicalToolError::InvalidParameter);
    }
    const std::uint32_t loopLen = lane.loopLength().value();
    if (target.value() >= loopLen) {
        return std::unexpected(MusicalToolError::PositionOutOfRange);
    }

    std::vector<AutomationNode> merged;
    merged.reserve(lane.nodes().size() + clipboard.relativeNodes.size());
    for (const auto& n : lane.nodes()) {
        if (!inWrappedHalfOpen(n.position.value(), target.value(), clipboard.span.value(), loopLen)) {
            merged.push_back(n);
        }
    }
    for (const auto& rn : clipboard.relativeNodes) {
        if (rn.position.value() >= clipboard.span.value()) {
            return std::unexpected(MusicalToolError::PositionOutOfRange);
        }
        const std::uint32_t absPosVal = wrapPosition(target.value(), static_cast<std::int64_t>(rn.position.value()), loopLen);
        auto absPos = TickPosition::create(absPosVal);
        if (!absPos) {
            return std::unexpected(MusicalToolError::PositionOutOfRange);
        }
        // Overwrite if wrapped clipboard itself collides on the same target tick (later node wins).
        auto existing = std::find_if(merged.begin(), merged.end(), [&](const AutomationNode& m) {
            return m.position == *absPos;
        });
        if (existing != merged.end()) {
            existing->value = rn.value;
            existing->interpolated = rn.interpolated;
        } else {
            merged.push_back(AutomationNode{*absPos, rn.value, rn.interpolated});
        }
    }

    auto after = AutomationLane::create(lane.param(), lane.loopLength(), merged);
    if (!after) {
        return std::unexpected(after.error());
    }
    return AutomationChangeSet{lane, std::move(*after)};
}

std::expected<AutomationChangeSet, MusicalToolError> shiftAutomationLane(
    const AutomationLane& lane, std::int64_t stepTicks) {
    const std::uint32_t loopLen = lane.loopLength().value();
    std::vector<AutomationNode> shifted;
    shifted.reserve(lane.nodes().size());
    for (const auto& n : lane.nodes()) {
        auto pos = TickPosition::create(wrapPosition(n.position.value(), stepTicks, loopLen));
        if (!pos) {
            return std::unexpected(MusicalToolError::PositionOutOfRange);
        }
        shifted.push_back(AutomationNode{*pos, n.value, n.interpolated});
    }
    auto after = AutomationLane::create(lane.param(), lane.loopLength(), shifted);
    if (!after) {
        return std::unexpected(after.error());
    }
    return AutomationChangeSet{lane, std::move(*after)};
}

// ============================================================================
// CORE-011: Euclidean Row Generator
// ============================================================================

std::expected<std::vector<bool>, MusicalToolError> generateEuclideanPattern(EuclideanSpec spec) {
    if (spec.steps == 0U || spec.events > spec.steps || spec.steps > 1024U) {
        return std::unexpected(MusicalToolError::InvalidEuclideanSpec);
    }

    std::vector<bool> base(spec.steps, false);
    if (spec.events > 0U) {
        // Bresenham/Euclidean even distribution placing the first onset at index 0.
        std::uint64_t prevBucket = 0U;
        for (std::uint32_t i = 0; i < spec.steps; ++i) {
            const std::uint64_t curBucket = (static_cast<std::uint64_t>(i) * spec.events) / spec.steps;
            if (i == 0U || curBucket != prevBucket) {
                base[i] = true;
            }
            prevBucket = curBucket;
        }
    }

    std::vector<bool> rotated(spec.steps, false);
    const std::int64_t n = static_cast<std::int64_t>(spec.steps);
    std::int64_t rot = spec.rotation % n;
    if (rot < 0) {
        rot += n;
    }
    for (std::uint32_t i = 0; i < spec.steps; ++i) {
        const std::uint32_t dst = static_cast<std::uint32_t>((static_cast<std::int64_t>(i) + rot) % n);
        rotated[dst] = base[i];
    }
    return rotated;
}

std::expected<Clip, MusicalToolError> generateEuclideanRowClip(
    ClipId clipId,
    TickDuration stepTicks,
    EuclideanSpec spec,
    Pitch pitch,
    Velocity velocity,
    std::uint32_t firstNoteId) {
    auto pattern = generateEuclideanPattern(spec);
    if (!pattern) {
        return std::unexpected(pattern.error());
    }
    const std::uint64_t totalTicks64 = static_cast<std::uint64_t>(spec.steps) * stepTicks.value();
    if (totalTicks64 > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
        return std::unexpected(MusicalToolError::InvalidEuclideanSpec);
    }
    auto loopLen = TickDuration::create(static_cast<std::uint32_t>(totalTicks64));
    if (!loopLen) {
        return std::unexpected(MusicalToolError::InvalidEuclideanSpec);
    }

    std::vector<Note> notes;
    std::uint32_t nextId = firstNoteId;
    for (std::uint32_t i = 0; i < spec.steps; ++i) {
        if (!(*pattern)[i]) {
            continue;
        }
        auto id = NoteId::create(nextId++);
        auto pos = TickPosition::create(i * stepTicks.value());
        if (!id || !pos) {
            return std::unexpected(MusicalToolError::DomainValidationFailed);
        }
        auto note = Note::create(*id, *pos, pitch, velocity, FiniteGate{stepTicks}, Always{});
        if (!note) {
            return std::unexpected(MusicalToolError::DomainValidationFailed);
        }
        notes.push_back(*note);
    }

    auto clip = Clip::create(clipId, *loopLen, notes);
    if (!clip) {
        return std::unexpected(MusicalToolError::DomainValidationFailed);
    }
    return *clip;
}

// ============================================================================
// Original Scales (Official 4.x)
// ============================================================================

std::span<const std::uint8_t> scaleIntervals(ScalePreset preset) noexcept {
    static constexpr std::array<std::uint8_t, 7> kMajor = {0, 2, 4, 5, 7, 9, 11};
    static constexpr std::array<std::uint8_t, 7> kMinor = {0, 2, 3, 5, 7, 8, 10};
    static constexpr std::array<std::uint8_t, 7> kDorian = {0, 2, 3, 5, 7, 9, 10};
    static constexpr std::array<std::uint8_t, 7> kPhrygian = {0, 1, 3, 5, 7, 8, 10};
    static constexpr std::array<std::uint8_t, 7> kLydian = {0, 2, 4, 6, 7, 9, 11};
    static constexpr std::array<std::uint8_t, 7> kMixolydian = {0, 2, 4, 5, 7, 9, 10};
    static constexpr std::array<std::uint8_t, 7> kLocrian = {0, 1, 3, 5, 6, 8, 10};
    static constexpr std::array<std::uint8_t, 5> kPentMinor = {0, 3, 5, 7, 10};
    static constexpr std::array<std::uint8_t, 5> kPentMajor = {0, 2, 4, 7, 9};
    static constexpr std::array<std::uint8_t, 12> kChromatic = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

    switch (preset) {
    case ScalePreset::Major: return kMajor;
    case ScalePreset::Minor: return kMinor;
    case ScalePreset::Dorian: return kDorian;
    case ScalePreset::Phrygian: return kPhrygian;
    case ScalePreset::Lydian: return kLydian;
    case ScalePreset::Mixolydian: return kMixolydian;
    case ScalePreset::Locrian: return kLocrian;
    case ScalePreset::PentatonicMinor: return kPentMinor;
    case ScalePreset::PentatonicMajor: return kPentMajor;
    case ScalePreset::Chromatic: return kChromatic;
    }
    return kMajor;
}

std::expected<bool, MusicalToolError> isPitchInScale(Scale scale, Pitch pitch) {
    if (scale.rootSemitone >= 12U) {
        return std::unexpected(MusicalToolError::InvalidScaleRoot);
    }
    int rel = (pitch.value() - static_cast<int>(scale.rootSemitone)) % 12;
    if (rel < 0) {
        rel += 12;
    }
    const auto intervals = scaleIntervals(scale.preset);
    return std::find(intervals.begin(), intervals.end(), static_cast<std::uint8_t>(rel)) != intervals.end();
}

std::expected<Pitch, MusicalToolError> quantizePitchToScale(Scale scale, Pitch pitch) {
    auto already = isPitchInScale(scale, pitch);
    if (!already) {
        return std::unexpected(already.error());
    }
    if (*already) {
        return pitch;
    }
    // Search outward: deterministic downward tie-break when equidistant.
    for (int dist = 1; dist <= 12; ++dist) {
        if (auto down = Pitch::create(pitch.value() - dist)) {
            if (isPitchInScale(scale, *down).value_or(false)) {
                return *down;
            }
        }
        if (auto up = Pitch::create(pitch.value() + dist)) {
            if (isPitchInScale(scale, *up).value_or(false)) {
                return *up;
            }
        }
    }
    return std::unexpected(MusicalToolError::PitchOutOfRange);
}

std::expected<Pitch, MusicalToolError> scaleDegreeToPitch(
    Scale scale, std::int32_t octave, std::int32_t degree) {
    if (scale.rootSemitone >= 12U) {
        return std::unexpected(MusicalToolError::InvalidScaleRoot);
    }
    const auto intervals = scaleIntervals(scale.preset);
    const std::int32_t degCount = static_cast<std::int32_t>(intervals.size());
    std::int32_t octShift = degree / degCount;
    std::int32_t idx = degree % degCount;
    if (idx < 0) {
        idx += degCount;
        --octShift;
    }
    const std::int64_t totalOctave = static_cast<std::int64_t>(octave) + static_cast<std::int64_t>(octShift);
    const std::int64_t midi = totalOctave * 12 +
                              static_cast<std::int64_t>(scale.rootSemitone) +
                              static_cast<std::int64_t>(intervals[static_cast<std::size_t>(idx)]);
    if (midi < std::numeric_limits<std::int32_t>::min() || midi > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected(MusicalToolError::PitchOutOfRange);
    }
    auto p = Pitch::create(static_cast<std::int32_t>(midi));
    if (!p) {
        return std::unexpected(MusicalToolError::PitchOutOfRange);
    }
    return *p;
}

// ============================================================================
// Original Arpeggiator (Official 4.x)
// ============================================================================

std::expected<std::vector<Pitch>, MusicalToolError> generateArpSequence(
    ArpConfig config,
    std::span<const Pitch> heldPitches,
    std::size_t stepCount,
    std::span<const std::uint32_t> randomTickets) {
    if (config.octaves < 1U || config.octaves > 4U) {
        return std::unexpected(MusicalToolError::InvalidArpConfig);
    }
    if (config.mode == ArpMode::Off || heldPitches.empty() || stepCount == 0U) {
        return std::vector<Pitch>{};
    }

    // Build sorted unique pitch pool expanded across `config.octaves`.
    std::vector<Pitch> base(heldPitches.begin(), heldPitches.end());
    std::sort(base.begin(), base.end(), [](Pitch a, Pitch b) { return a.value() < b.value(); });
    base.erase(std::unique(base.begin(), base.end()), base.end());

    std::vector<Pitch> pool;
    pool.reserve(base.size() * config.octaves);
    for (std::uint8_t oct = 0; oct < config.octaves; ++oct) {
        for (const Pitch p : base) {
            const std::int64_t shifted = static_cast<std::int64_t>(p.value()) + static_cast<std::int64_t>(oct) * 12;
            if (shifted > std::numeric_limits<std::int32_t>::max()) {
                return std::unexpected(MusicalToolError::PitchOutOfRange);
            }
            auto np = Pitch::create(static_cast<std::int32_t>(shifted));
            if (!np) {
                return std::unexpected(MusicalToolError::PitchOutOfRange);
            }
            pool.push_back(*np);
        }
    }
    std::sort(pool.begin(), pool.end(), [](Pitch a, Pitch b) { return a.value() < b.value(); });
    pool.erase(std::unique(pool.begin(), pool.end()), pool.end());

    std::vector<Pitch> out;
    out.reserve(stepCount);

    switch (config.mode) {
    case ArpMode::Off:
        return out;
    case ArpMode::Up:
        for (std::size_t i = 0; i < stepCount; ++i) {
            out.push_back(pool[i % pool.size()]);
        }
        return out;
    case ArpMode::Down:
        for (std::size_t i = 0; i < stepCount; ++i) {
            out.push_back(pool[pool.size() - 1U - (i % pool.size())]);
        }
        return out;
    case ArpMode::Both: {
        if (pool.size() == 1U) {
            out.assign(stepCount, pool[0]);
            return out;
        }
        const std::size_t cycleLen = (pool.size() - 1U) * 2U;
        for (std::size_t i = 0; i < stepCount; ++i) {
            const std::size_t pos = i % cycleLen;
            const std::size_t idx = (pos < pool.size()) ? pos : (cycleLen - pos);
            out.push_back(pool[idx]);
        }
        return out;
    }
    case ArpMode::Random: {
        if (randomTickets.size() < stepCount) {
            return std::unexpected(MusicalToolError::TicketShortage);
        }
        for (std::size_t i = 0; i < stepCount; ++i) {
            out.push_back(pool[randomTickets[i] % pool.size()]);
        }
        return out;
    }
    }
    return std::unexpected(MusicalToolError::InvalidArpConfig);
}

} // namespace deluge::core
