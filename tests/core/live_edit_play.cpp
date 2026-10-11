// SPDX-License-Identifier: GPL-3.0-or-later
#include "editing.hpp"
#include "performance_fixture.hpp"
#include <iostream>
using namespace performance_fixture;
int main() {
    const auto finite = note(1, 2, 3);
    const std::array notes{finite, drone()};
    const auto original = clip(notes);
    const std::array<NoteEdit, 1> edits{DeleteNote{{drone(), NotePart::Head, *TickPosition::create(0)}}};
    auto change = editNotes(original, original.id(), edits);
    if (!change) return 1;
    auto p = player(original);
    std::vector<TimedEvent> sink;
    auto first = p.schedule(tick(0), tick(4));
    if (!first) return 2;
    append(sink, *first);
    auto published = publishClip(p, original, change->after(), tick(4));
    if (!published) return 3;
    append(sink, published->releases);
    auto undone = change->undo(change->after());
    if (!undone) return 4;
    auto restored = publishClip(published->player, change->after(), *undone, tick(4));
    if (!restored || !restored->releases.empty()) return 5;
    auto next = restored->player.schedule(tick(4), tick(12));
    if (!next) return 6;
    append(sink, *next);
    auto off = restored->player.stop(tick(12));
    if (!off) return 7;
    append(sink, *off);
    const std::vector want{
        expected(0, EventKind::On, 2, 0, 72), expected(2, EventKind::On, 1, 2),
        expected(4, EventKind::Off, 2, 0, 72), expected(5, EventKind::Off, 1, 2),
        expected(8, EventKind::On, 2, 8, 72), expected(10, EventKind::On, 1, 10),
        expected(12, EventKind::Off, 1, 10), expected(12, EventKind::Off, 2, 8, 72)};
    const auto final = restored->player.state();
    if (sink != want || final.active || !final.sounding.empty() || final.cursor != tick(12) ||
        final.activation != activation() || final.origin != tick(0) || final.history != ConditionHistory{} ||
        final.nextOnsets != std::vector<std::optional<AbsoluteTick>>(2) || restored->player.snapshot() != original) {
        std::cerr << "CoreLiveEditPlay trace/state mismatch\n";
        return 8;
    }
    std::cout << "CoreLiveEditPlay: delete/publish/undo/publish/play/stop matched 8 events\n";
    return 0;
}
