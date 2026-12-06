// SPDX-License-Identifier: GPL-3.0-or-later
// Bare-metal RZ/A1L entry & link-check harness for Layers 1-4 (T043 / T045).
// Verifies that the entire DDD stack compiles and links cleanly under
// arm-none-eabi-g++ + newlib against RZ/A1L SRAM/SDRAM memory regions without
// pulling in any legacy globals or monolithic context objects.

#include "platform_shell.hpp"
#include <array>

namespace {
alignas(8) float gDmaOutL[deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames]{};
alignas(8) float gDmaOutR[deluge::adapters::platform::DelugeApplicationShell::kHardwareBlockFrames]{};
} // namespace

extern "C" int deluge_ddd_baremetal_entry() {
    using namespace deluge::core;
    using namespace deluge::adapters::platform;

    auto n1 = Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    if (!n1) return 1;
    auto c1 = Clip::create(*ClipId::create(1), *TickDuration::create(16), std::array{*n1});
    if (!c1) return 2;
    auto tr = Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{*c1}});
    if (!tr) return 3;
    auto sec = Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1)});
    if (!sec) return 4;
    auto proj = Project::create(std::array{*tr}, std::array{*sec});
    if (!proj) return 5;

    std::vector<deluge::adapters::persistence::ImportedPatchSummary> patches{
        {"InitSaw", "saw", 16, 48, 700, 64, false}
    };
    auto shell = DelugeApplicationShell::create(
        std::move(*proj), std::move(patches),
        *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24));
    if (!shell) return 6;

    auto ok = shell->processAudioIsrBlock({gDmaOutL, gDmaOutR});
    return ok.has_value() ? 0 : 7;
}

int main() {
    return deluge_ddd_baremetal_entry();
}
