// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "platform_shell.hpp"
#include <array>
#include <memory>

namespace deluge::firmware::rza1 {

inline std::unique_ptr<adapters::platform::DelugeApplicationShell> buildBuiltInDemoShell() {
    using namespace deluge::core;
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(100), FiniteGate{*TickDuration::create(16)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(24), *Pitch::create(64),
        *Velocity::create(100), FiniteGate{*TickDuration::create(16)}, Always{});
    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(48), *Pitch::create(67),
        *Velocity::create(100), FiniteGate{*TickDuration::create(16)}, Always{});
    const auto n4 = *Note::create(
        *NoteId::create(4), *TickPosition::create(72), *Pitch::create(72),
        *Velocity::create(105), FiniteGate{*TickDuration::create(16)}, Always{});

    const auto clip = *Clip::create(*ClipId::create(1), *TickDuration::create(96), std::array{n1, n2, n3, n4});
    const auto track = *Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{clip}});
    const auto sec = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1)});
    auto proj = Project::create(std::array{track}, std::array{sec});
    if (!proj) return nullptr;
    adapters::persistence::ImportedPatchSummary patch{};
    patch.name = "DemoSaw";
    patch.osc1Type = "saw";

    auto shell = adapters::platform::DelugeApplicationShell::create(
        std::move(*proj), {patch}, *SampleRate::create(44100u), *BPM::create(120u), *TicksPerQuarter::create(24u));
    return shell ? std::make_unique<adapters::platform::DelugeApplicationShell>(std::move(*shell)) : nullptr;
}

} // namespace deluge::firmware::rza1
