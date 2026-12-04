// SPDX-License-Identifier: GPL-3.0-or-later
#include "project.hpp"
#include <iostream>
#include <vector>

using namespace deluge::core;

int main() {
    // Build a 2-track project (Synth + Kit with independent 8/6-tick rows) and 2 Sections.
    std::vector<Note> synthA = {
        *Note::create(*NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
                      *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{}),
    };
    std::vector<Note> synthB = {
        *Note::create(*NoteId::create(2), *TickPosition::create(0), *Pitch::create(67),
                      *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{}),
    };
    std::vector<ClipDefinition> synthClips = {
        SynthClip{*Clip::create(*ClipId::create(10), *TickDuration::create(8), synthA)},
        SynthClip{*Clip::create(*ClipId::create(11), *TickDuration::create(8), synthB)},
    };
    auto tSynth = *Track::create(*TrackId::create(1), TrackKind::Synth, synthClips);

    std::vector<Note> kickNotes = {
        *Note::create(*NoteId::create(101), *TickPosition::create(0), *Pitch::create(36),
                      *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{}),
    };
    std::vector<Note> hatNotes = {
        *Note::create(*NoteId::create(102), *TickPosition::create(0), *Pitch::create(42),
                      *Velocity::create(90), FiniteGate{*TickDuration::create(2)}, *Iteration::create(2, 2)),
    };
    std::vector<KitRow> rows = {
        *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(8), kickNotes),
        *KitRow::create(*DrumRowId::create(2), *Pitch::create(42), *TickDuration::create(6), hatNotes),
    };
    std::vector<ClipDefinition> kitClips = {*KitClip::create(*ClipId::create(20), *TickDuration::create(8), rows)};
    auto tKit = *Track::create(*TrackId::create(2), TrackKind::Kit, kitClips);

    std::vector<Track> tracks = {tSynth, tKit};
    std::vector<ClipId> s0 = {*ClipId::create(10), *ClipId::create(20)};
    std::vector<ClipId> s1 = {*ClipId::create(11), *ClipId::create(20)};
    std::vector<Section> sections = {
        *Section::create(*SectionId::create(0), 0, s0),
        *Section::create(*SectionId::create(1), 0, s1),
    };
    const auto proj0 = *Project::create(tracks, sections);

    // Edit + undo + redo check
    std::vector<Note> edited = {
        *Note::create(*NoteId::create(99), *TickPosition::create(0), *Pitch::create(72),
                      *Velocity::create(105), FiniteGate{*TickDuration::create(4)}, Always{}),
    };
    auto change = replaceProjectClip(proj0, *TrackId::create(1),
                                     SynthClip{*Clip::create(*ClipId::create(11), *TickDuration::create(8), edited)});
    if (!change) return 1;
    auto undone = undoProjectChange(change->after, *change);
    if (!undone || *undone != proj0) return 2;
    auto redone = redoProjectChange(*undone, *change);
    if (!redone || *redone != change->after) return 3;

    // Schedule 24 ticks with section launch at tick 8
    auto sched = *RtProjectScheduler::create(*redone, 16, 64);
    if (!sched.startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0))) return 4;
    sched.navigateView(ViewMode::ArrangerView); // must NOT interrupt Session playback
    if (!sched.requestSectionLaunch(*SectionId::create(1), *AbsoluteTick::create(8))) return 5;

    const TrackTimedEvent dummy{*TrackId::create(1), *ClipId::create(10), std::nullopt,
                                TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                           *Pitch::create(0), *Velocity::create(1)}};
    std::vector<TrackTimedEvent> out(128, dummy);
    std::size_t totalEvents = 0;
    for (std::uint64_t t = 0; t < 24; t += 4) {
        auto r = sched.stepInto(*AbsoluteTick::create(t), *AbsoluteTick::create(t + 4), {}, out, {64, 16, 64});
        if (!r) return 6;
        totalEvents += r->eventCount;
    }
    if (sched.playbackMode() != PlaybackMode::Session || sched.activeSection() != SectionId::create(1)) return 7;
    std::cout << "CoreProjectPlay OK: " << totalEvents << " multi-track events, active section 1\n";
    return 0;
}
