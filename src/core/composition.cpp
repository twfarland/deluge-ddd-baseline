// SPDX-License-Identifier: GPL-3.0-or-later
#include "composition.hpp"

namespace deluge::core {

std::expected<TickPosition, ValidationError> advance(TickPosition position, TickDuration duration) {
    if (duration.value() > UINT32_MAX - position.value()) {
        return std::unexpected(ValidationError::Overflow);
    }
    return TickPosition::create(position.value() + duration.value());
}

Note::Note(NoteId id, TickPosition onset, Pitch pitch, Velocity velocity,
           Articulation articulation, Condition condition)
    : id_(id), onset_(onset), pitch_(pitch), velocity_(velocity),
      articulation_(articulation), condition_(condition) {}

std::expected<Note, ValidationError> Note::create(NoteId id, TickPosition onset, Pitch pitch,
                                                Velocity velocity, Articulation articulation,
                                                Condition condition) {
    if (auto gate = std::get_if<FiniteGate>(&articulation)) {
        auto end = advance(onset, gate->duration);
        if (!end) {
            return std::unexpected(end.error());
        }
    } else if (onset.value() != 0) {
        return std::unexpected(ValidationError::SustainOnset);
    }
    return Note(id, onset, pitch, velocity, articulation, condition);
}

Clip::Clip(ClipId id, TickDuration loopLength, std::span<const Note> notes)
    : id_(id), loopLength_(loopLength), notes_(notes.begin(), notes.end()) {}

std::expected<Clip, ValidationError> Clip::create(ClipId id, TickDuration loopLength,
                                                std::span<const Note> notes) {
    for (std::size_t i = 0; i < notes.size(); ++i) {
        const auto& note = notes[i];
        if (note.onset().value() >= loopLength.value()) {
            return std::unexpected(ValidationError::OnsetOutsideLoop);
        }
        for (std::size_t j = 0; j < i; ++j) {
            const auto& previous = notes[j];
            if (note.id() == previous.id()) {
                return std::unexpected(ValidationError::DuplicateNoteId);
            }
            if (note.pitch() == previous.pitch()) {
                if (note.onset() == previous.onset()) {
                    return std::unexpected(ValidationError::DuplicateOnset);
                }
                if (std::holds_alternative<SustainedLoop>(note.articulation()) ||
                    std::holds_alternative<SustainedLoop>(previous.articulation())) {
                    return std::unexpected(ValidationError::SustainCollision);
                }
            }
        }
    }
    return Clip(id, loopLength, notes);
}

} // namespace deluge::core
