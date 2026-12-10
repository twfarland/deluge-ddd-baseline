// SPDX-License-Identifier: GPL-3.0-or-later
#include "arpeggiator.hpp"
#include <algorithm>

namespace deluge::core {

void RtArpeggiator::setConfig(ArpConfig cfg) noexcept {
    cfg.numOctaves = std::clamp<std::uint8_t>(cfg.numOctaves, 1u, 4u);
    cfg.rateTicks = std::clamp<std::uint32_t>(cfg.rateTicks, 1u, 384u);
    cfg.gateNormalized = std::clamp(cfg.gateNormalized, 0.05f, 0.98f);
    config_ = cfg;
}

void RtArpeggiator::emitSoundingOff(
    AbsoluteTick atTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept {
    if (!soundingActive_) return;
    auto pitch = Pitch::create(static_cast<std::int32_t>(soundingPitch_));
    auto vel = Velocity::create(1u);
    if (pitch && vel && outCount < out.size()) {
        out[outCount++] = TimedEvent{atTick, EventKind::Off, soundingId_, *pitch, *vel};
    }
    soundingActive_ = false;
}

void RtArpeggiator::noteOn(std::uint8_t pitch, std::uint8_t velocity, AbsoluteTick nowTick) noexcept {
    const std::uint8_t clampedPitch = static_cast<std::uint8_t>(pitch & 0x7Fu);
    const std::uint8_t clampedVel = std::clamp<std::uint8_t>(velocity, 1u, 127u);

    for (std::size_t i = 0; i < heldCount_; ++i) {
        if (held_[i].pitch == clampedPitch) {
            held_[i].velocity = clampedVel;
            return;
        }
    }
    if (heldCount_ >= kMaxHeldNotes) return;

    const bool wasEmpty = (heldCount_ == 0u);
    held_[heldCount_++] = HeldNote{clampedPitch, clampedVel};
    std::sort(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(heldCount_),
              [](const HeldNote& a, const HeldNote& b) { return a.pitch < b.pitch; });

    if (wasEmpty) {
        stepIndex_ = 0u;
        directionUp_ = (config_.mode != ArpMode::Down);
        nextStepTick_ = nowTick.value();
        phaseArmed_ = true;
    }
}

void RtArpeggiator::noteOff(
    std::uint8_t pitch, AbsoluteTick nowTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept {
    const std::uint8_t clampedPitch = static_cast<std::uint8_t>(pitch & 0x7Fu);
    for (std::size_t i = 0; i < heldCount_; ++i) {
        if (held_[i].pitch == clampedPitch) {
            for (std::size_t j = i + 1u; j < heldCount_; ++j) held_[j - 1u] = held_[j];
            --heldCount_;
            break;
        }
    }
    if (heldCount_ == 0u) {
        phaseArmed_ = false;
        emitSoundingOff(nowTick, out, outCount);
    }
}

void RtArpeggiator::pickNextStep(int randomTicket, std::uint8_t& outPitch, std::uint8_t& outVel) noexcept {
    const std::size_t totalSteps = heldCount_ * static_cast<std::size_t>(config_.numOctaves);
    if (totalSteps == 0u) return;

    std::size_t chosen = 0u;
    if (config_.mode == ArpMode::Up) {
        chosen = stepIndex_ % totalSteps;
        stepIndex_ = (chosen + 1u) % totalSteps;
    } else if (config_.mode == ArpMode::Down) {
        const std::size_t rev = stepIndex_ % totalSteps;
        chosen = totalSteps - 1u - rev;
        stepIndex_ = (rev + 1u) % totalSteps;
    } else if (config_.mode == ArpMode::Both) {
        chosen = std::min(stepIndex_, totalSteps - 1u);
        if (totalSteps > 1u) {
            if (directionUp_) {
                if (chosen + 1u >= totalSteps) { directionUp_ = false; stepIndex_ = chosen - 1u; }
                else stepIndex_ = chosen + 1u;
            } else {
                if (chosen == 0u) { directionUp_ = true; stepIndex_ = 1u; }
                else stepIndex_ = chosen - 1u;
            }
        }
    } else {
        const std::size_t safeTicket = static_cast<std::size_t>(randomTicket < 0 ? -randomTicket : randomTicket);
        chosen = (safeTicket + stepIndex_) % totalSteps;
        ++stepIndex_;
    }

    const std::size_t octave = chosen / heldCount_;
    const std::size_t noteIdx = chosen % heldCount_;
    const int transposed = static_cast<int>(held_[noteIdx].pitch) + static_cast<int>(octave) * 12;
    outPitch = static_cast<std::uint8_t>(std::clamp(transposed, 0, 127));
    outVel = held_[noteIdx].velocity;
}

void RtArpeggiator::stepInto(
    AbsoluteTick beginTick,
    AbsoluteTick endTick,
    int randomTicket,
    std::span<TimedEvent> out,
    std::size_t& outCount) noexcept {
    if (config_.mode == ArpMode::Off) {
        emitSoundingOff(beginTick, out, outCount);
        return;
    }
    if (endTick.value() <= beginTick.value()) return;

    const std::uint64_t gateTicks = std::max<std::uint64_t>(
        1ULL, static_cast<std::uint64_t>(static_cast<float>(config_.rateTicks) * config_.gateNormalized));

    for (std::uint64_t guard = 0u; guard < 32u; ++guard) {
        const bool dueOff = soundingActive_ && (soundingReleaseTick_ < endTick.value());
        const bool dueOn = phaseArmed_ && (heldCount_ > 0u) && (nextStepTick_ < endTick.value());
        if (!dueOff && !dueOn) break;

        if (dueOff && (!dueOn || soundingReleaseTick_ <= nextStepTick_)) {
            const std::uint64_t offT = std::max(soundingReleaseTick_, beginTick.value());
            emitSoundingOff(*AbsoluteTick::create(offT), out, outCount);
            continue;
        }
        const std::uint64_t onT = std::max(nextStepTick_, beginTick.value());
        if (soundingActive_) emitSoundingOff(*AbsoluteTick::create(onT), out, outCount);

        std::uint8_t p = 60u, v = 100u;
        pickNextStep(randomTicket + static_cast<int>(guard), p, v);
        auto pitch = Pitch::create(static_cast<std::int32_t>(p));
        auto vel = Velocity::create(v);
        auto act = ActivationId::create(++nextActivation_);
        auto nid = NoteId::create(static_cast<std::uint32_t>(p) + 1u);
        auto onTick = AbsoluteTick::create(onT);
        if (pitch && vel && act && nid && onTick && outCount < out.size()) {
            soundingId_ = EventIdentity{*act, *nid, *onTick};
            soundingPitch_ = p;
            soundingVel_ = v;
            soundingReleaseTick_ = onT + gateTicks;
            soundingActive_ = true;
            out[outCount++] = TimedEvent{*onTick, EventKind::On, soundingId_, *pitch, *vel};
        }
        nextStepTick_ = onT + static_cast<std::uint64_t>(config_.rateTicks);
    }
}

void RtArpeggiator::stopInto(
    AbsoluteTick atTick, std::span<TimedEvent> out, std::size_t& outCount) noexcept {
    emitSoundingOff(atTick, out, outCount);
    heldCount_ = 0u;
    phaseArmed_ = false;
    stepIndex_ = 0u;
}

} // namespace deluge::core
