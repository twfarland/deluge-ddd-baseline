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
struct SetVelocity final { NoteTarget target; Velocity velocity; };
struct SetCondition final { NoteTarget target; Condition condition; };
using NoteEdit = std::variant<EnterNote, ToggleHead, DeleteNote, SetLength, SetVelocity, SetCondition>;

enum class EditFailure { WrongClip, StaleClip, MissingNote, StaleNote, InvalidTarget, InvalidValue,
                         UnsupportedRepetition };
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

// Owned editor metadata, not authored Clip or runtime state. There is no registry.
struct Disabled final { bool operator==(const Disabled&) const = default; };
struct Enabled final { TickDuration interval; bool operator==(const Enabled&) const = default; };
using RepetitionCapture = std::variant<Disabled, Enabled>;
class CrossScreenScope final {
public:
    static CrossScreenScope disabled(ClipId clip) { return CrossScreenScope(clip, Disabled{}); }
    ClipId clipId() const { return clip_; }
    RepetitionCapture capture() const { return capture_; }
    // Activation while enabled retains the original capture (even if the supplied
    // span now differs). Deactivate first to recapture. No zoom/scroll discovery.
    std::expected<CrossScreenScope, EditError> activate(const Clip&, TickDuration visibleSpan) const;
    CrossScreenScope deactivate() const { return disabled(clip_); }
    std::expected<CrossScreenScope, EditError> normalize(const Clip& resized) const;
    bool operator==(const CrossScreenScope&) const = default;
private:
    CrossScreenScope(ClipId clip, RepetitionCapture capture) : clip_(clip), capture_(capture) {}
    ClipId clip_;
    RepetitionCapture capture_;
};

// IDs correspond one-for-one to ascending planned positions, including the
// selected position. Shell supplies them; the planner never generates identities.
struct RepeatCreate final {
    Velocity velocity;
    Articulation articulation;
    Condition condition;
    std::span<const NoteId> identities;
};
struct RepeatDelete final {};
struct RepeatLength final { TickDuration duration; };
struct RepeatVelocity final { Velocity velocity; };
struct RepeatCondition final { Condition condition; };
using RepeatedEdit = std::variant<RepeatCreate, RepeatDelete, RepeatLength, RepeatVelocity, RepeatCondition>;

// This pitched slice has only clip loops, no independently looping rows.
std::expected<std::vector<TickPosition>, EditError> correspondingPositions(
    const Clip&, const CrossScreenScope&, TickPosition selected);

// Planning checks current against the shell's expected snapshot BEFORE resolving
// corresponding notes. Returned change set is an owned plan: redo(current) is
// checked atomic application, undo(after) restores the entire gesture. No hidden
// publication/history. Replanning against stale expected input also rejects.
std::expected<NoteChangeSet, EditError> planRepeatedEdit(
    const Clip& current, const Clip& expected, const CrossScreenScope&,
    TickPosition selected, Pitch, const RepeatedEdit&);

} // namespace deluge::core
