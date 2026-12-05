// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_cv_adapters.hpp"

#include <algorithm>
#include <cmath>

namespace deluge::adapters::io {

std::expected<MidiMpeAdapter, IoAdapterError> MidiMpeAdapter::createStandard(MidiChannel channel) {
    return MidiMpeAdapter(channel.value());
}

std::expected<MidiMpeAdapter, IoAdapterError> MidiMpeAdapter::createMpe(MpeZoneConfig zone) {
    if (zone.firstMemberChannel.value() > zone.lastMemberChannel.value()) {
        return std::unexpected(IoAdapterError::InvalidMpeZone);
    }
    if (zone.masterChannel.value() >= zone.firstMemberChannel.value() &&
        zone.masterChannel.value() <= zone.lastMemberChannel.value()) {
        return std::unexpected(IoAdapterError::InvalidMpeZone);
    }
    return MidiMpeAdapter(zone);
}

std::expected<void, IoAdapterError> MidiMpeAdapter::consumeEvents(
    std::span<const core::TrackTimedEvent> events,
    std::vector<TimedMidiMessage>& out) {
    std::vector<ActiveMpeVoice> stagedVoices = activeVoices_;
    std::uint8_t stagedNext = nextMemberChannel_;
    std::vector<TimedMidiMessage> stagedOut;
    stagedOut.reserve(events.size());

    for (const auto& te : events) {
        const std::int32_t pitchVal = te.event.pitch.value();
        if (pitchVal < 0 || pitchVal > 127) {
            return std::unexpected(IoAdapterError::PitchOutOfMidiRange);
        }
        const auto noteByte = static_cast<std::uint8_t>(pitchVal);
        const auto velByte = te.event.velocity.value();

        if (!mpeEnabled_) {
            const auto kind = (te.event.kind == core::EventKind::On)
                                  ? MidiMessageKind::NoteOn
                                  : MidiMessageKind::NoteOff;
            stagedOut.push_back(TimedMidiMessage{
                te.event.tick, kind, fixedChannel_, noteByte,
                (kind == MidiMessageKind::NoteOn) ? velByte : std::uint8_t{0}});
            continue;
        }

        // MPE mode: allocate distinct member channel per active voice.
        if (te.event.kind == core::EventKind::On) {
            const bool duplicateId = std::any_of(stagedVoices.begin(), stagedVoices.end(),
                                                 [&](const ActiveMpeVoice& v) { return v.identity == te.event.identity; });
            if (duplicateId) {
                return std::unexpected(IoAdapterError::DuplicateVoiceIdentity);
            }
            const std::uint8_t first = mpeZone_->firstMemberChannel.value();
            const std::uint8_t last = mpeZone_->lastMemberChannel.value();
            const std::uint8_t count = static_cast<std::uint8_t>(last - first + 1U);
            std::uint8_t chosen = 0U;
            for (std::uint8_t attempt = 0; attempt < count; ++attempt) {
                const std::uint8_t cand = static_cast<std::uint8_t>(
                    first + ((stagedNext - first + attempt) % count));
                const bool inUse = std::any_of(stagedVoices.begin(), stagedVoices.end(),
                                               [&](const ActiveMpeVoice& v) { return v.memberChannel == cand; });
                if (!inUse) {
                    chosen = cand;
                    stagedNext = static_cast<std::uint8_t>(first + ((cand - first + 1U) % count));
                    break;
                }
            }
            if (chosen == 0U) {
                return std::unexpected(IoAdapterError::MemberChannelExhausted);
            }
            stagedVoices.push_back(ActiveMpeVoice{te.event.identity, chosen});
            stagedOut.push_back(TimedMidiMessage{te.event.tick, MidiMessageKind::NoteOn, chosen, noteByte, velByte});
        } else {
            auto it = std::find_if(stagedVoices.begin(), stagedVoices.end(),
                                   [&](const ActiveMpeVoice& v) { return v.identity == te.event.identity; });
            if (it == stagedVoices.end()) {
                return std::unexpected(IoAdapterError::UnknownVoiceIdentity);
            }
            const std::uint8_t ch = it->memberChannel;
            stagedVoices.erase(it);
            stagedOut.push_back(TimedMidiMessage{te.event.tick, MidiMessageKind::NoteOff, ch, noteByte, 0U});
        }
    }

    // Atomic commit.
    activeVoices_ = std::move(stagedVoices);
    nextMemberChannel_ = stagedNext;
    out.insert(out.end(), stagedOut.begin(), stagedOut.end());
    return {};
}

std::expected<void, IoAdapterError> MidiMpeAdapter::emitClockPulses(
    core::AbsoluteTick begin,
    core::AbsoluteTick end,
    core::TicksPerQuarter ticksPerQuarter,
    std::vector<TimedMidiMessage>& out) {
    if (end.value() < begin.value()) {
        return std::unexpected(IoAdapterError::InvalidWindow);
    }
    if (begin == end) {
        return {};
    }
    // MIDI Clock is fixed at 24 pulses per quarter note.
    // Pulse index k falls at tick floor(k * tpq / 24).
    const std::uint64_t tpq = ticksPerQuarter.value();
    if (begin.value() > (UINT64_MAX - (tpq - 1ULL)) / 24ULL) {
        return std::unexpected(IoAdapterError::InvalidWindow);
    }
    const std::uint64_t firstPulse = (begin.value() * 24ULL + tpq - 1ULL) / tpq;
    for (std::uint64_t k = firstPulse;; ++k) {
        if (k > UINT64_MAX / tpq) {
            return std::unexpected(IoAdapterError::InvalidWindow);
        }
        const std::uint64_t tickVal = (k * tpq) / 24ULL;
        if (tickVal >= end.value()) {
            break;
        }
        if (tickVal >= begin.value()) {
            out.push_back(TimedMidiMessage{
                core::AbsoluteTick::create(tickVal).value(),
                MidiMessageKind::ClockPulse, 0U, 0U, 0U});
        }
    }
    return {};
}

std::expected<CvGateAdapter, IoAdapterError> CvGateAdapter::create(
    std::uint8_t channel, CvCalibration calibration) {
    if (channel < 1U || channel > 2U) {
        return std::unexpected(IoAdapterError::InvalidChannel);
    }
    if (calibration.millivoltsPerOctave <= 0 || calibration.minMillivolts > calibration.maxMillivolts) {
        return std::unexpected(IoAdapterError::InvalidCalibration);
    }
    return CvGateAdapter(channel, calibration);
}

std::int32_t CvGateAdapter::pitchToMillivolts(core::Pitch pitch) const noexcept {
    const std::int64_t semitones = static_cast<std::int64_t>(pitch.value()) - calibration_.zeroVoltMidiPitch;
    const std::int64_t mv = (semitones * calibration_.millivoltsPerOctave) / 12;
    if (mv < calibration_.minMillivolts) {
        return calibration_.minMillivolts;
    }
    if (mv > calibration_.maxMillivolts) {
        return calibration_.maxMillivolts;
    }
    return static_cast<std::int32_t>(mv);
}

std::expected<void, IoAdapterError> CvGateAdapter::consumeEvents(
    std::span<const core::TrackTimedEvent> events,
    std::vector<CvGateEvent>& out) {
    for (const auto& te : events) {
        if (te.event.kind == core::EventKind::On) {
            heldStack_.push_back(HeldNote{te.event.identity, te.event.pitch});
            out.push_back(CvGateEvent{te.event.tick, channel_, true, pitchToMillivolts(te.event.pitch)});
        } else {
            auto it = std::find_if(heldStack_.begin(), heldStack_.end(),
                                   [&](const HeldNote& h) { return h.identity == te.event.identity; });
            if (it == heldStack_.end()) {
                continue;
            }
            const bool wasTop = (std::next(it) == heldStack_.end());
            heldStack_.erase(it);
            if (!wasTop) {
                // Releasing a non-top held note does not change the currently sounding CV/Gate.
                continue;
            }
            if (heldStack_.empty()) {
                out.push_back(CvGateEvent{te.event.tick, channel_, false, pitchToMillivolts(te.event.pitch)});
            } else {
                // Legato return to previous held note under last-note priority.
                out.push_back(CvGateEvent{te.event.tick, channel_, true, pitchToMillivolts(heldStack_.back().pitch)});
            }
        }
    }
    return {};
}

} // namespace deluge::adapters::io
