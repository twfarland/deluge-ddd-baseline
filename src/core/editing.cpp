// SPDX-License-Identifier: GPL-3.0-or-later
#include "editing.hpp"
#include <exception>
#include <memory>

namespace deluge::core {
namespace {
EditError failure(EditFailure reason) { return {reason, std::nullopt}; }
EditError invalid(ValidationError reason) { return {EditFailure::InvalidValue, reason}; }

std::expected<std::size_t, EditError> resolve(const Clip& clip, const NoteTarget& target) {
    for (std::size_t i = 0; i < clip.notes().size(); ++i) {
        const auto& note = clip.notes()[i];
        if (note.id() != target.expected.id()) continue;
        if (note != target.expected) return std::unexpected(failure(EditFailure::StaleNote));
        bool valid = target.part == NotePart::Head && target.at == note.onset();
        if (target.part == NotePart::Tail && target.at.value() > note.onset().value()) {
            auto articulation = note.articulation();
            if (auto gate = std::get_if<FiniteGate>(&articulation)) {
                valid = target.at.value() < note.onset().value() + gate->duration.value();
            } else {
                valid = target.at.value() < clip.loopLength().value();
            }
        }
        if (!valid) return std::unexpected(failure(EditFailure::InvalidTarget));
        return i;
    }
    return std::unexpected(failure(EditFailure::MissingNote));
}

std::expected<Clip, EditError> editOne(const Clip& clip, const NoteEdit& edit) {
    std::vector<Note> notes;
    if (const auto* enter = std::get_if<EnterNote>(&edit)) {
        for (const auto& note : clip.notes()) notes.push_back(note);
        notes.push_back(enter->note);
    } else {
        const NoteTarget& target = std::visit([](const auto& command) -> const NoteTarget& {
            if constexpr (std::is_same_v<std::decay_t<decltype(command)>, EnterNote>) {
                // Unreachable: EnterNote was handled above. Avoid a borrowed
                // dummy target or a universal command context.
                std::terminate();
            } else return command.target;
        }, edit);
        auto index = resolve(clip, target);
        if (!index) return std::unexpected(index.error());
        const auto* length = std::get_if<SetLength>(&edit);
        const auto* velocity = std::get_if<SetVelocity>(&edit);
        const auto* condition = std::get_if<SetCondition>(&edit);
        if (!length && target.part != NotePart::Head) {
            return std::unexpected(failure(EditFailure::InvalidTarget));
        }
        for (std::size_t i = 0; i < clip.notes().size(); ++i) {
            const auto& note = clip.notes()[i];
            if (i != *index) { notes.push_back(note); continue; }
            if (velocity || condition) {
                auto replacement = Note::create(note.id(), note.onset(), note.pitch(),
                    velocity ? velocity->velocity : note.velocity(), note.articulation(),
                    condition ? condition->condition : note.condition());
                if (!replacement) return std::unexpected(invalid(replacement.error()));
                notes.push_back(*replacement);
                continue;
            }
            if (!length) continue;
            // Check overflow before clamping: bad arithmetic is not silently repaired.
            auto end = advance(note.onset(), length->duration);
            if (!end) return std::unexpected(invalid(end.error()));
            auto duration = length->duration;
            // P012: extending a gate clamps at the next authored same-pitch onset.
            // Existing overlaps remain valid values; shortening does not repair them.
            auto oldArticulation = target.expected.articulation();
            auto oldGate = std::get_if<FiniteGate>(&oldArticulation);
            if (!oldGate || duration.value() > oldGate->duration.value()) {
                for (const auto& next : clip.notes()) {
                    if (next.pitch() == note.pitch() && next.onset().value() > note.onset().value() &&
                        next.onset().value() < note.onset().value() + duration.value()) {
                        duration = *TickDuration::create(next.onset().value() - note.onset().value());
                    }
                }
            }
            auto replacement = Note::create(note.id(), note.onset(), note.pitch(), note.velocity(),
                                             FiniteGate{duration}, note.condition());
            if (!replacement) return std::unexpected(invalid(replacement.error()));
            notes.push_back(*replacement);
        }
    }
    auto result = Clip::create(clip.id(), clip.loopLength(), notes);
    if (!result) return std::unexpected(invalid(result.error()));
    return std::move(*result);
}

std::expected<Clip, EditError> restore(const Clip& current, const Clip& expected, const Clip& result) {
    if (current.id() != expected.id()) return std::unexpected(failure(EditFailure::WrongClip));
    if (current != expected) return std::unexpected(failure(EditFailure::StaleClip));
    return Clip(result);
}
}

std::expected<NoteChangeSet, EditError> editNotes(const Clip& clip, ClipId expectedClip,
                                                std::span<const NoteEdit> edits) {
    if (clip.id() != expectedClip) return std::unexpected(failure(EditFailure::WrongClip));
    // Locally owned staging only; Clip assignment remains deliberately unavailable.
    auto staged = std::make_unique<Clip>(clip);
    for (const auto& edit : edits) {
        auto next = editOne(*staged, edit);
        if (!next) return std::unexpected(next.error());
        staged = std::make_unique<Clip>(std::move(*next));
    }
    return NoteChangeSet(clip, *staged);
}
std::expected<Clip, EditError> NoteChangeSet::undo(const Clip& current) const {
    return restore(current, after_, before_);
}
std::expected<Clip, EditError> NoteChangeSet::redo(const Clip& current) const {
    return restore(current, before_, after_);
}
std::expected<CrossScreenScope, EditError> CrossScreenScope::activate(
    const Clip& clip, TickDuration visibleSpan) const {
    if (clip.id() != clip_) return std::unexpected(failure(EditFailure::WrongClip));
    if (std::holds_alternative<Enabled>(capture_)) return normalize(clip);
    if (visibleSpan.value() >= clip.loopLength().value()) return disabled(clip_);
    return CrossScreenScope(clip_, Enabled{visibleSpan});
}
std::expected<CrossScreenScope, EditError> CrossScreenScope::normalize(const Clip& clip) const {
    if (clip.id() != clip_) return std::unexpected(failure(EditFailure::WrongClip));
    if (const auto* enabled = std::get_if<Enabled>(&capture_)) {
        if (enabled->interval.value() >= clip.loopLength().value()) return disabled(clip_);
    }
    return *this;
}
std::expected<std::vector<TickPosition>, EditError> correspondingPositions(
    const Clip& clip, const CrossScreenScope& scope, TickPosition selected) {
    if (clip.id() != scope.clipId()) return std::unexpected(failure(EditFailure::WrongClip));
    if (selected.value() >= clip.loopLength().value())
        return std::unexpected(failure(EditFailure::InvalidTarget));
    auto capture = scope.capture();
    std::vector<TickPosition> positions;
    if (const auto* enabled = std::get_if<Enabled>(&capture)) {
        // Require explicit resize normalization, rather than silently changing
        // the meaning of a gesture passed an obsolete enabled scope.
        if (enabled->interval.value() >= clip.loopLength().value())
            return std::unexpected(failure(EditFailure::InvalidValue));
        const std::uint64_t interval = enabled->interval.value();
        for (std::uint64_t at = selected.value() % interval; at < clip.loopLength().value(); at += interval)
            positions.push_back(*TickPosition::create(at));
    } else positions.push_back(selected);
    return positions;
}
std::expected<NoteChangeSet, EditError> planRepeatedEdit(
    const Clip& current, const Clip& expected, const CrossScreenScope& scope,
    TickPosition selected, Pitch pitch, const RepeatedEdit& edit) {
    if (current.id() != expected.id() || current.id() != scope.clipId())
        return std::unexpected(failure(EditFailure::WrongClip));
    if (current != expected) return std::unexpected(failure(EditFailure::StaleClip));
    auto positions = correspondingPositions(expected, scope, selected);
    if (!positions) return std::unexpected(positions.error());
    const bool repeating = std::holds_alternative<Enabled>(scope.capture());
    std::vector<NoteEdit> commands;
    if (const auto* create = std::get_if<RepeatCreate>(&edit)) {
        if (create->identities.size() != positions->size())
            return std::unexpected(failure(EditFailure::InvalidValue));
        if (repeating && std::holds_alternative<SustainedLoop>(create->articulation))
            return std::unexpected(failure(EditFailure::UnsupportedRepetition));
        for (std::size_t i = 0; i < positions->size(); ++i) {
            auto note = Note::create(create->identities[i], (*positions)[i], pitch,
                                    create->velocity, create->articulation, create->condition);
            if (!note) return std::unexpected(invalid(note.error()));
            commands.push_back(EnterNote{*note});
        }
    } else {
        for (auto position : *positions) {
            for (const auto& note : expected.notes()) {
                if (note.pitch() != pitch || note.onset() != position) continue;
                // Enabled property/deletion gestures on drones are explicitly
                // unsupported; disabled ordinary edits retain T004 semantics.
                if (repeating && std::holds_alternative<SustainedLoop>(note.articulation()))
                    return std::unexpected(failure(EditFailure::UnsupportedRepetition));
                const NoteTarget target{note, NotePart::Head, position};
                std::visit([&](const auto& command) {
                    using T = std::decay_t<decltype(command)>;
                    if constexpr (std::is_same_v<T, RepeatDelete>) commands.push_back(DeleteNote{target});
                    else if constexpr (std::is_same_v<T, RepeatLength>) commands.push_back(SetLength{target, command.duration});
                    else if constexpr (std::is_same_v<T, RepeatVelocity>) commands.push_back(SetVelocity{target, command.velocity});
                    else if constexpr (std::is_same_v<T, RepeatCondition>) commands.push_back(SetCondition{target, command.condition});
                }, edit);
            }
        }
    }
    return editNotes(expected, expected.id(), commands);
}
} // namespace deluge::core
