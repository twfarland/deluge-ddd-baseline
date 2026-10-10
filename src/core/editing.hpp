// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "composition.hpp"
#include <optional>

namespace deluge::core {

// Shell resolves selection and supplies identities. No hit testing or effects here.
enum class NotePart { Head, Tail };
struct NoteTarget final {
    Note expected;
    NotePart part;
    TickPosition at;
};
struct EnterNote final { Note note; };
struct ToggleHead final { NoteTarget target; };
struct DeleteNote final { NoteTarget target; };
// Explicit conversion to a finite gate, even when duration equals the loop.
// A target may be the head or a verified tail; neither creates another onset.
struct SetLength final { NoteTarget target; TickDuration duration; };
using NoteEdit = std::variant<EnterNote, ToggleHead, DeleteNote, SetLength>;

enum class EditFailure { WrongClip, StaleClip, MissingNote, StaleNote, InvalidTarget, InvalidValue };
struct EditError final {
    EditFailure failure;
    std::optional<ValidationError> validation;
    bool operator==(const EditError&) const = default;
};

// Owned immutable snapshots. Only a successful checked transaction constructs one.
// The shell owns history/cursor and publishes returned values after success.
class NoteChangeSet final {
public:
    NoteChangeSet(const NoteChangeSet&) = default;
    NoteChangeSet(NoteChangeSet&&) = default;
    NoteChangeSet& operator=(const NoteChangeSet&) = delete;
    NoteChangeSet& operator=(NoteChangeSet&&) = delete;
    const Clip& before() const & { return before_; }
    const Clip& after() const & { return after_; }
    const Clip& before() const && = delete;
    const Clip& after() const && = delete;
    std::expected<Clip, EditError> undo(const Clip& current) const;
    std::expected<Clip, EditError> redo(const Clip& current) const;
private:
    NoteChangeSet(const Clip& before, const Clip& after) : before_(before), after_(after) {}
    friend std::expected<NoteChangeSet, EditError> editNotes(const Clip&, ClipId, std::span<const NoteEdit>);
    Clip before_, after_;
};

// Commands are sequential: each expected note refers to the staged state at
// that command. Each intermediate aggregate must validate. Failure returns no
// change set and leaves both supplied composition and caller history untouched.
std::expected<NoteChangeSet, EditError> editNotes(const Clip&, ClipId expectedClip,
                                                std::span<const NoteEdit>);

} // namespace deluge::core
