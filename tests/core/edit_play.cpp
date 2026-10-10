// SPDX-License-Identifier: GPL-3.0-or-later
#include "editing.hpp"
#include "performance_fixture.hpp"
#include <iostream>
using namespace performance_fixture;
int main() {
    const auto empty = clip();
    const auto finite = note(1, 2, 3);
    const std::array<NoteEdit, 2> enter{EnterNote{finite}, EnterNote{drone()}};
    auto entered = editNotes(empty, empty.id(), enter);
    if (!entered) return 1;
    const std::array<NoteEdit, 1> length{SetLength{{finite, NotePart::Head, finite.onset()}, *TickDuration::create(4)}};
    auto edited = editNotes(entered->after(), empty.id(), length);
    if (!edited) return 2;
    auto undone = edited->undo(edited->after());
    if (!undone || *undone != entered->after()) return 3;
    auto redone = edited->redo(*undone);
    if (!redone || *redone != edited->after() || !empty.notes().empty()) return 4;
    auto runtime = ClipPlayer::activate(*redone, activation(), tick(0));
    if (!runtime) return 5;
    // Recording sink is shell-owned. Two contiguous forward loops, then stop.
    std::vector<TimedEvent> sink;
    for (std::uint64_t begin : {0ULL, 8ULL}) {
        auto batch = runtime->schedule(tick(begin), tick(begin + 8));
        if (!batch) return 6;
        append(sink, *batch);
    }
    auto stopped = runtime->stop(tick(16));
    if (!stopped) return 7;
    append(sink, *stopped);
    const std::vector expectedTrace{
        expected(0, EventKind::On, 2, 0, 72),
        expected(2, EventKind::On, 1, 2), expected(6, EventKind::Off, 1, 2),
        expected(10, EventKind::On, 1, 10), expected(14, EventKind::Off, 1, 10),
        expected(16, EventKind::Off, 2, 0, 72)};
    if (sink != expectedTrace || runtime->state().active || !runtime->state().sounding.empty()) {
        std::cerr << "CoreEditPlay trace/state mismatch\n";
        return 8;
    }
    for (const auto& event : sink) {
        std::cout << event.tick.value() << ' ' << (event.kind == EventKind::On ? "on" : "off")
                  << " note=" << event.identity.note.value() << " onset=" << event.identity.onset.value()
                  << " activation=" << event.identity.activation.value() << '\n';
    }
    std::cout << "CoreEditPlay: enter/edit undo/redo two loops and stop matched 6 events\n";
    return 0;
}
