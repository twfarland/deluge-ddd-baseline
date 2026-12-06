// SPDX-License-Identifier: GPL-3.0-or-later
// Bare-metal Cortex-A9 execution test for QEMU -M vexpress-a9 (zero OS / zero Linux kernel).
#include "platform_shell.hpp"
#include "wav_codec.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

extern "C" {
extern char __heap_start__;
extern char __heap_end__;
void* __dso_handle = nullptr;
void _init() {}
void _fini() {}
void* _sbrk(int incr) {
    static char* cur = &__heap_start__;
    char* prev = cur;
    if (cur + incr > &__heap_end__) return reinterpret_cast<void*>(-1);
    cur += incr;
    return prev;
}
}

namespace {

// Minimal PL011 UART0 output on QEMU vexpress-a9 (0x10009000) so stdout works without semihosting stdio overhead.
void uartPuts(const char* s) noexcept {
    volatile std::uint32_t* const uartDr = reinterpret_cast<volatile std::uint32_t*>(0x10009000u);
    while (*s) {
        *uartDr = static_cast<std::uint32_t>(static_cast<unsigned char>(*s++));
    }
}

} // namespace

int main() {
    using namespace deluge::core;
    using namespace deluge::adapters::media;
    using namespace deluge::adapters::platform;

    uartPuts("[BARE-METAL CORTEX-A9] Booted with VFPv3/NEON enabled (zero OS)\n");

    // 1. Verify SD sandbox policy on bare-metal Cortex-A9.
    auto policy = SdPathPolicy::create();
    if (!policy || policy->validateWrite("/SONGS/ORIG.XML").has_value()) {
        uartPuts("[FAIL] SdPathPolicy write protection\n");
        return 1;
    }
    auto redirected = policy->redirectSavePath("/SONGS/ORIG.XML");
    if (!redirected || *redirected != "/DELUGE_DDD/SONGS/ORIG.XML") {
        uartPuts("[FAIL] SdPathPolicy redirectSavePath\n");
        return 1;
    }

    // 2. Build a 4-track project (Subtractive + FM + Wavetable + Kit) and hydrate DelugeApplicationShell.
    const auto n1 = *Note::create(
        *NoteId::create(1), *TickPosition::create(0), *Pitch::create(60),
        *Velocity::create(110), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n2 = *Note::create(
        *NoteId::create(2), *TickPosition::create(0), *Pitch::create(67),
        *Velocity::create(100), FiniteGate{*TickDuration::create(4)}, Always{});
    const auto n3 = *Note::create(
        *NoteId::create(3), *TickPosition::create(0), *Pitch::create(55),
        *Velocity::create(95), FiniteGate{*TickDuration::create(8)}, Always{});
    const auto n4 = *Note::create(
        *NoteId::create(4), *TickPosition::create(0), *Pitch::create(36),
        *Velocity::create(120), FiniteGate{*TickDuration::create(2)}, Always{});

    const auto c1 = *Clip::create(*ClipId::create(1), *TickDuration::create(8), std::array{n1});
    const auto c2 = *Clip::create(*ClipId::create(2), *TickDuration::create(8), std::array{n2});
    const auto c3 = *Clip::create(*ClipId::create(3), *TickDuration::create(8), std::array{n3});
    const auto kr = *KitRow::create(*DrumRowId::create(1), *Pitch::create(36), *TickDuration::create(4), std::array{n4});
    const auto c4 = *KitClip::create(*ClipId::create(4), *TickDuration::create(8), std::array{kr});

    const auto tr1 = *Track::create(*TrackId::create(1), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c1}});
    const auto tr2 = *Track::create(*TrackId::create(2), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c2}});
    const auto tr3 = *Track::create(*TrackId::create(3), TrackKind::Synth, std::array<ClipDefinition, 1>{SynthClip{c3}});
    const auto tr4 = *Track::create(*TrackId::create(4), TrackKind::Kit, std::array<ClipDefinition, 1>{c4});
    const auto sec = *Section::create(*SectionId::create(0), 0, std::array{*ClipId::create(1), *ClipId::create(2), *ClipId::create(3), *ClipId::create(4)});
    auto proj = Project::create(std::array{tr1, tr2, tr3, tr4}, std::array{sec});
    if (!proj) {
        uartPuts("[FAIL] Project::create\n");
        return 1;
    }

    deluge::adapters::persistence::ImportedPatchSummary p1{}; p1.name = "Sub"; p1.osc1Type = "saw";
    deluge::adapters::persistence::ImportedPatchSummary p2{}; p2.name = "Fm"; p2.mode = "fm"; p2.osc1Type = "fm";
    deluge::adapters::persistence::ImportedPatchSummary p3{}; p3.name = "Wt"; p3.osc1Type = "wavetable";
    deluge::adapters::persistence::ImportedPatchSummary p4{}; p4.name = "Kit";

    auto shell = DelugeApplicationShell::create(
        *proj, {p1, p2, p3, p4},
        *SampleRate::create(44100), *BPM::create(120), *TicksPerQuarter::create(24), *policy);
    if (!shell || shell->hydratedTrackCount() != 4u) {
        uartPuts("[FAIL] DelugeApplicationShell::create\n");
        return 1;
    }

    // 3. Execute 64 consecutive 128-frame stereo audio blocks (8,192 frames) on bare-metal Cortex-A9!
    std::array<float, 128> outL{};
    std::array<float, 128> outR{};
    double energy = 0.0;
    for (int blk = 0; blk < 64; ++blk) {
        if (blk == 20) (void)shell->enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 64u, true});
        if (blk == 36) (void)shell->enqueueIsrCommand({IsrCommandKind::SetStutter, 0u, 0u, false});
        if (!shell->processAudioIsrBlock({outL, outR})) {
            uartPuts("[FAIL] processAudioIsrBlock\n");
            return 1;
        }
        for (std::size_t i = 0; i < 128u; ++i) {
            if (!std::isfinite(outL[i]) || outL[i] < -1.0f || outL[i] > 1.0f ||
                !std::isfinite(outR[i]) || outR[i] < -1.0f || outR[i] > 1.0f) {
                uartPuts("[FAIL] non-finite or out-of-range sample\n");
                return 1;
            }
            energy += static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
        }
    }

    if (energy < 0.1) {
        uartPuts("[FAIL] silent output\n");
        return 1;
    }

    // 4. Verify WAV encode -> decode roundtrip on bare-metal Cortex-A9.
    auto wav = encodeStereoWav16(outL, outR, 44100u);
    if (!wav || !decodeWavBytes(*wav)) {
        uartPuts("[FAIL] WAV codec roundtrip\n");
        return 1;
    }

    uartPuts("BAREMETAL_QEMU_CORTEX_A9_PASSED (4-track Subtractive+FM+Wavetable+Kit, 8192 stereo frames, SdPathPolicy, WAV codec)\n");
    return 0;
}
