// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "performance.hpp"
#include <array>
namespace performance_fixture {
using namespace deluge::core;
inline AbsoluteTick tick(std::uint64_t t) { return *AbsoluteTick::create(t); }
inline ActivationId activation(std::uint64_t n = 1) { return *ActivationId::create(n); }
inline Note note(std::uint32_t id, std::uint32_t onset, std::uint32_t length,
                 std::int32_t pitch = 60, Condition condition = Always{}) {
    return *Note::create(*NoteId::create(id), *TickPosition::create(onset), *Pitch::create(pitch),
        *Velocity::create(90), FiniteGate{*TickDuration::create(length)}, condition);
}
inline Note drone(std::uint32_t id = 2, Condition condition = Always{}) {
    return *Note::create(*NoteId::create(id), *TickPosition::create(0), *Pitch::create(72),
        *Velocity::create(90), SustainedLoop{}, condition);
}
inline Clip clip(std::span<const Note> notes = {}, std::uint32_t length = 8) {
    return *Clip::create(*ClipId::create(1), *TickDuration::create(length), notes);
}
inline ClipPlayer player(const Clip& c, std::uint64_t origin = 0, std::uint64_t id = 1) {
    return *ClipPlayer::activate(c, activation(id), tick(origin));
}
inline TimedEvent expected(std::uint64_t t, EventKind kind, std::uint32_t noteId,
                           std::uint64_t onset, std::int32_t pitch = 60, std::uint64_t act = 1) {
    return {tick(t), kind, {activation(act), *NoteId::create(noteId), tick(onset)},
            *Pitch::create(pitch), *Velocity::create(90)};
}
inline void append(std::vector<TimedEvent>& sink, const std::vector<TimedEvent>& events) {
    sink.insert(sink.end(), events.begin(), events.end());
}
}
