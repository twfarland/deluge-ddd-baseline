// SPDX-License-Identifier: GPL-3.0-or-later
#include "midi_input_adapter.hpp"
#include <limits>
#include <numeric>

namespace deluge::adapters::io {
namespace {

// Portable exact floor(a * b / d) without __uint128_t or floating-point drift.
// Returns nullopt iff the final quotient overflows uint64_t.
std::optional<std::uint64_t> mulDivFloorU64(
    std::uint64_t a, std::uint64_t b, std::uint64_t d) noexcept {
    if (d == 0) return std::nullopt;
    const std::uint64_t q1 = a / d;
    const std::uint64_t r1 = a % d;
    const std::uint64_t q2 = b / d;
    const std::uint64_t r2 = b % d;

    // Exact identity:
    // (q1*d + r1)*(q2*d + r2) / d = q1*q2*d + q1*r2 + q2*r1 + floor(r1*r2 / d).
    std::uint64_t total = 0;
    if (q1 != 0 && q2 != 0) {
        if (q1 > UINT64_MAX / q2) return std::nullopt;
        const std::uint64_t qq = q1 * q2;
        if (qq > UINT64_MAX / d) return std::nullopt;
        total = qq * d;
    }
    if (q1 != 0 && r2 != 0) {
        if (q1 > UINT64_MAX / r2) return std::nullopt;
        const std::uint64_t term = q1 * r2;
        if (total > UINT64_MAX - term) return std::nullopt;
        total += term;
    }
    if (q2 != 0 && r1 != 0) {
        if (q2 > UINT64_MAX / r1) return std::nullopt;
        const std::uint64_t term = q2 * r1;
        if (total > UINT64_MAX - term) return std::nullopt;
        total += term;
    }
    // Exact MSB-first bit-by-bit floor(r1 * r2 / d) for any r1, r2 < d up to UINT64_MAX:
    std::uint64_t remQ = 0;
    std::uint64_t remR = 0;
    for (int bit = 63; bit >= 0; --bit) {
        // Double (remQ, remR) mod d:
        const std::uint64_t carry = (remR >= d - remR) ? 1U : 0U;
        if (remQ > (UINT64_MAX - carry) / 2U) return std::nullopt;
        remQ = remQ * 2U + carry;
        remR = carry ? (remR - (d - remR)) : (remR + remR);
        if (((r2 >> static_cast<unsigned>(bit)) & 1U) != 0) {
            if (remR >= d - r1) {
                if (remQ == UINT64_MAX) return std::nullopt;
                ++remQ;
                remR -= (d - r1);
            } else {
                remR += r1;
            }
        }
    }

    if (total > UINT64_MAX - remQ) return std::nullopt;
    return total + remQ;
}

} // namespace

MidiMpeInputAdapter MidiMpeInputAdapter::createStandard(std::optional<MidiChannel> listenChannel) {
    return MidiMpeInputAdapter(listenChannel);
}

std::expected<MidiMpeInputAdapter, MidiInputError> MidiMpeInputAdapter::createMpe(MpeZoneConfig zone) {
    const auto m = zone.masterChannel.value();
    const auto first = zone.firstMemberChannel.value();
    const auto last = zone.lastMemberChannel.value();
    if (first > last || (m >= first && m <= last)) {
        return std::unexpected(MidiInputError::InvalidMpeZone);
    }
    return MidiMpeInputAdapter(zone);
}

bool MidiMpeInputAdapter::isMemberChannel(std::uint8_t ch) const noexcept {
    if (!mpeEnabled_ || !mpeZone_.has_value()) return false;
    return ch >= mpeZone_->firstMemberChannel.value() && ch <= mpeZone_->lastMemberChannel.value();
}

std::expected<void, MidiInputError> MidiMpeInputAdapter::consumeMessages(
    std::span<const TimedMidiMessage> messages,
    std::vector<MidiInputEvent>& out) {
    // Stage into temporary vector for atomicity on error.
    std::vector<MidiInputEvent> staged;
    staged.reserve(messages.size());
    auto nextStates = memberStates_;
    std::uint64_t nextPulses = clockPulses_;

    for (const auto& msg : messages) {
        if (msg.kind == MidiMessageKind::ClockPulse) {
            staged.push_back(MidiInputClockPulse{msg.tick, nextPulses++});
            continue;
        }
        if (msg.kind == MidiMessageKind::Start) {
            staged.push_back(MidiInputTransport{msg.tick, MidiTransportCommandKind::Start});
            continue;
        }
        if (msg.kind == MidiMessageKind::Continue) {
            staged.push_back(MidiInputTransport{msg.tick, MidiTransportCommandKind::Continue});
            continue;
        }
        if (msg.kind == MidiMessageKind::Stop) {
            staged.push_back(MidiInputTransport{msg.tick, MidiTransportCommandKind::Stop});
            continue;
        }

        if (msg.channel < 1 || msg.channel > 16 || msg.data1 > 127 || msg.data2 > 127) {
            return std::unexpected(MidiInputError::InvalidMidiDataByte);
        }

        if (!mpeEnabled_) {
            if (listenChannel_.has_value() && msg.channel != listenChannel_->value()) {
                continue;
            }
            if (msg.kind == MidiMessageKind::NoteOn) {
                auto p = core::Pitch::create(static_cast<std::int32_t>(msg.data1));
                if (!p) return std::unexpected(MidiInputError::InvalidMidiDataByte);
                if (msg.data2 == 0) {
                    staged.push_back(MidiInputNoteOff{msg.tick, *p, msg.channel});
                } else {
                    auto v = core::Velocity::create(msg.data2);
                    if (!v) return std::unexpected(MidiInputError::InvalidMidiDataByte);
                    staged.push_back(MidiInputNoteOn{msg.tick, *p, *v, msg.channel});
                }
            } else if (msg.kind == MidiMessageKind::NoteOff) {
                auto p = core::Pitch::create(static_cast<std::int32_t>(msg.data1));
                if (!p) return std::unexpected(MidiInputError::InvalidMidiDataByte);
                staged.push_back(MidiInputNoteOff{msg.tick, *p, msg.channel});
            }
            continue;
        }

        // MPE mode: process member channels.
        if (!isMemberChannel(msg.channel)) {
            continue;
        }
        auto& st = nextStates[msg.channel];

        if (msg.kind == MidiMessageKind::NoteOn) {
            auto p = core::Pitch::create(static_cast<std::int32_t>(msg.data1));
            if (!p) return std::unexpected(MidiInputError::InvalidMidiDataByte);
            if (msg.data2 == 0) {
                staged.push_back(MidiInputNoteOff{msg.tick, *p, msg.channel});
                if (st.activePitch == *p) st.activePitch.reset();
            } else {
                auto v = core::Velocity::create(msg.data2);
                if (!v) return std::unexpected(MidiInputError::InvalidMidiDataByte);
                if (st.activePitch.has_value()) {
                    staged.push_back(MidiInputNoteOff{msg.tick, *st.activePitch, msg.channel});
                }
                st.activePitch = *p;
                st.pitchBend = 0;
                st.pressure = 0;
                st.slideCc74 = 64;
                staged.push_back(MidiInputNoteOn{msg.tick, *p, *v, msg.channel});
            }
        } else if (msg.kind == MidiMessageKind::NoteOff) {
            auto p = core::Pitch::create(static_cast<std::int32_t>(msg.data1));
            if (!p) return std::unexpected(MidiInputError::InvalidMidiDataByte);
            staged.push_back(MidiInputNoteOff{msg.tick, *p, msg.channel});
            if (st.activePitch == *p) st.activePitch.reset();
        } else if (msg.kind == MidiMessageKind::PitchBend) {
            const std::uint16_t raw14 =
                static_cast<std::uint16_t>(msg.data1) |
                static_cast<std::uint16_t>(static_cast<std::uint16_t>(msg.data2) << 7u);
            st.pitchBend = static_cast<std::int16_t>(static_cast<int>(raw14) - 8192);
            if (st.activePitch.has_value()) {
                staged.push_back(MidiInputMpeExpression{
                    msg.tick, *st.activePitch, msg.channel, st.pitchBend, st.pressure, st.slideCc74});
            }
        } else if (msg.kind == MidiMessageKind::ChannelPressure) {
            st.pressure = msg.data1;
            if (st.activePitch.has_value()) {
                staged.push_back(MidiInputMpeExpression{
                    msg.tick, *st.activePitch, msg.channel, st.pitchBend, st.pressure, st.slideCc74});
            }
        } else if (msg.kind == MidiMessageKind::ControlChange && msg.data1 == 74) {
            st.slideCc74 = msg.data2;
            if (st.activePitch.has_value()) {
                staged.push_back(MidiInputMpeExpression{
                    msg.tick, *st.activePitch, msg.channel, st.pitchBend, st.pressure, st.slideCc74});
            }
        }
    }

    memberStates_ = nextStates;
    clockPulses_ = nextPulses;
    out.insert(out.end(), staged.begin(), staged.end());
    return {};
}

std::expected<ExternalClockSync, MidiInputError> ExternalClockSync::create(
    core::TicksPerQuarter targetTpqn,
    core::AbsoluteTick origin,
    std::uint32_t numerator,
    std::uint32_t denominator) {
    if (numerator == 0 || denominator == 0) {
        return std::unexpected(MidiInputError::InvalidClockRatio);
    }
    const std::uint64_t rawNum = static_cast<std::uint64_t>(targetTpqn.value()) * numerator;
    const std::uint64_t rawDen = 24ULL * denominator;
    const std::uint64_t g = std::gcd(rawNum, rawDen);
    return ExternalClockSync(targetTpqn, origin, rawNum / g, rawDen / g);
}

std::expected<core::AbsoluteTick, MidiInputError> ExternalClockSync::tickForPulse(
    std::uint64_t pulseIndex) const noexcept {
    const auto delta = mulDivFloorU64(pulseIndex, num_, den_);
    if (!delta) return std::unexpected(MidiInputError::ClockOverflow);
    if (origin_.value() > UINT64_MAX - *delta) {
        return std::unexpected(MidiInputError::ClockOverflow);
    }
    auto t = core::AbsoluteTick::create(origin_.value() + *delta);
    if (!t) return std::unexpected(MidiInputError::ClockOverflow);
    return *t;
}

std::expected<core::AbsoluteTick, MidiInputError> ExternalClockSync::advancePulse() noexcept {
    auto t = tickForPulse(pulseCount_);
    if (!t) return std::unexpected(t.error());
    ++pulseCount_;
    return *t;
}

void ExternalClockSync::reset(core::AbsoluteTick newOrigin) noexcept {
    origin_ = newOrigin;
    pulseCount_ = 0;
}

std::expected<std::size_t, core::RecordingError> feedMidiInputToLiveRecorder(
    std::span<const MidiInputEvent> events,
    core::LiveRecorder& recorder) {
    std::size_t applied = 0;
    for (const auto& ev : events) {
        if (const auto* on = std::get_if<MidiInputNoteOn>(&ev)) {
            auto r = recorder.recordNoteOn(on->pitch, on->velocity, on->tick);
            if (!r) return std::unexpected(r.error());
            ++applied;
        } else if (const auto* off = std::get_if<MidiInputNoteOff>(&ev)) {
            auto r = recorder.recordNoteOff(off->pitch, off->tick);
            if (!r) return std::unexpected(r.error());
            ++applied;
        } else if (const auto* tr = std::get_if<MidiInputTransport>(&ev)) {
            if (tr->command == MidiTransportCommandKind::Stop) {
                auto flushed = recorder.flushHeldNotes(tr->tick);
                if (!flushed) return std::unexpected(flushed.error());
                applied += *flushed;
            }
        }
    }
    return applied;
}

} // namespace deluge::adapters::io
