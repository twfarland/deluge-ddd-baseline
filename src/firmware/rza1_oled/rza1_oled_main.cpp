/*
 * Copyright © 2026 Deluge DDD Fork Contributors
 *
 * This file is part of The Synthstrom Audible Deluge Firmware.
 *
 * The Synthstrom Audible Deluge Firmware is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 */

#include "din_midi_stream.hpp"
#include "fatfs_sandbox_storage.hpp"
#include "oled_framebuffer.hpp"
#include "pad_grid_renderer.hpp"
#include "platform_shell.hpp"
#include "rza1_board_init.hpp"
#include "rza1_hardware_io.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include "OSLikeStuff/timers_interrupts/timers_interrupts.h"
#include "RZA1/cache/cache.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/mtu/mtu.h"
#include "RZA1/oled/oled_low_level.h"
#include "RZA1/uart/sio_char.h"
#include "definitions.h"
#include "deluge/drivers/oled/oled.h"
#include "deluge/drivers/uart/uart.h"
#include "deluge/util/cfunctions.h"

extern void disk_timerproc(unsigned int msPassed);
extern int oledPendingMessageToSend;
}

namespace {

namespace core = deluge::core;
namespace io = deluge::adapters::io;
namespace platform = deluge::adapters::platform;
namespace ui = deluge::adapters::ui;
using deluge::firmware::rza1::FatFsSandboxedStorageBackend;
using deluge::firmware::rza1::HardwareEncoderBank;
using deluge::firmware::rza1::SsiAudioDmaPump;

constexpr uint8_t kPicSetLedOff = 152;
constexpr uint8_t kPicSetLedOn = 188;
constexpr uint8_t kPicRespNextPadOff = 252;
constexpr uint8_t kPicRespNoPresses = 254;
constexpr uint8_t kPicPadButtonsEnd = 180;

constexpr uint8_t buttonCode(uint8_t x, uint8_t y) noexcept {
	return static_cast<uint8_t>(9u * (y + 16u) + x);
}

constexpr uint8_t kBtnPlay = buttonCode(8, 3);
constexpr uint8_t kBtnRecord = buttonCode(8, 2);
constexpr uint8_t kBtnShift = buttonCode(8, 0);
constexpr uint8_t kBtnLoad = buttonCode(6, 1);
constexpr uint8_t kBtnSave = buttonCode(6, 3);
constexpr uint8_t kBtnBack = buttonCode(7, 1);
constexpr uint8_t kBtnSelectEnc = buttonCode(4, 3);
constexpr uint8_t kBtnTriplets = buttonCode(8, 1);

constexpr uint8_t kLedPlay = static_cast<uint8_t>(3u * 9u + 8u);
constexpr uint8_t kLedLoad = static_cast<uint8_t>(1u * 9u + 6u);

struct FirmwareRuntime final {
	FatFsSandboxedStorageBackend storage{};
	SsiAudioDmaPump audioPump{};
	HardwareEncoderBank encoders{};
	io::DinMidiByteParser midiInParser{};
	std::unique_ptr<platform::DelugeApplicationShell> shell;

	std::vector<std::string> songFiles;
	std::size_t selectedSongIdx{0};
	uint8_t selectedTrackIdx{0};
	std::string activeSongName{"DEMO SYNTH"};
	std::string activeSongPath{"/SONGS/DEMO.XML"};
	std::string popupNotice;
	uint16_t popupExpireTick{0};
	bool popupActive{false};
	bool browserOpen{false};
	bool stutterActive{false};
	bool shiftHeld{false};
	bool nextEventIsPress{true};

	alignas(32) std::array<uint8_t, ui::OledFramebuffer::kByteSize> oledDmaBufs[2]{};
	uint8_t oledBufIndex{0};
	ui::OledFramebuffer oledFb{};
	ui::PadGridRgbFrame padGrid{};
	std::size_t nextPadColPair{0};
	bool oledDirty{true};
	bool oledTimerPending{false};
	uint16_t oledTimerDue{0};
	uint16_t lastSlowTick50ms{0};
	uint16_t lastUiRefreshTick{0};
	uint16_t lastPadStreamTick{0};
	uint64_t lastMidiClockTick{0};
	bool lastTransportPlaying{false};
};

FirmwareRuntime g_rt;

void setPopup(std::string_view text) {
	g_rt.popupNotice = std::string(text);
	g_rt.popupActive = true;
	g_rt.popupExpireTick = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(1800u));
	g_rt.oledDirty = true;
}

std::unique_ptr<platform::DelugeApplicationShell> buildBuiltInDemoShell() {
	using namespace core;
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
	deluge::adapters::persistence::ImportedPatchSummary patch{};
	patch.name = "DemoSaw";
	patch.osc1Type = "saw";

	auto shell = platform::DelugeApplicationShell::create(
		std::move(*proj), {patch}, *SampleRate::create(44100u), *BPM::create(120u), *TicksPerQuarter::create(24u));
	return shell ? std::make_unique<platform::DelugeApplicationShell>(std::move(*shell)) : nullptr;
}

void loadSongByIndex(std::size_t index) {
	if (index >= g_rt.songFiles.size()) return;
	const std::string& filename = g_rt.songFiles[index];
	const std::string fullPath = "/SONGS/" + filename;
	auto loaded = platform::DelugeApplicationShell::createFromSongFile(fullPath, g_rt.storage);
	if (!loaded) {
		setPopup("LOAD ERR");
		return;
	}
	g_rt.shell = std::make_unique<platform::DelugeApplicationShell>(std::move(loaded->first));
	g_rt.selectedSongIdx = index;
	g_rt.selectedTrackIdx = 0u;
	g_rt.activeSongName = filename;
	g_rt.activeSongPath = fullPath;
	g_rt.browserOpen = false;
	g_rt.stutterActive = false;
	g_rt.lastMidiClockTick = g_rt.shell->transportTick().value();
	setPopup("LOADED");
}

void handlePadEvent(ui::PicPadCoord pad, bool isPress) {
	if (!g_rt.shell) return;
	if (pad.x == 16u) {
		if (isPress && pad.y < g_rt.shell->hydratedTrackCount()) {
			if (auto tid = g_rt.shell->trackIdAt(pad.y)) {
				(void)g_rt.shell->enqueueIsrCommand(
					platform::SetTrackMuteCmd{tid->value(), !g_rt.shell->isTrackMuted(pad.y)});
				g_rt.oledDirty = true;
			}
		}
		return;
	}
	if (pad.x == 17u) {
		if (isPress && pad.y < 4u) {
			(void)g_rt.shell->enqueueIsrCommand(platform::LaunchSectionCmd{pad.y, 0u});
			g_rt.oledDirty = true;
		}
		return;
	}
	if (pad.y < g_rt.shell->hydratedTrackCount()) {
		g_rt.selectedTrackIdx = pad.y;
		if (auto tid = g_rt.shell->trackIdAt(pad.y)) {
			const bool isKit = g_rt.shell->hydratedEngineKind(pad.y) == platform::HydratedEngineKind::SampleKit;
			const uint8_t pitch = isKit ? static_cast<uint8_t>(36u + (pad.x & 7u)) : static_cast<uint8_t>(48u + pad.x);
			if (isPress) (void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOnCmd{tid->value(), pitch, 105u});
			else (void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOffCmd{tid->value(), pitch});
		}
	}
}

void handleButtonPress(uint8_t code) {
	if (!g_rt.shell) return;
	if (code == kBtnPlay) {
		if (g_rt.shell->transportPlaying()) (void)g_rt.shell->enqueueIsrCommand(platform::StopTransportCmd{});
		else (void)g_rt.shell->enqueueIsrCommand(platform::StartTransportCmd{});
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnLoad) {
		if (!g_rt.browserOpen) g_rt.browserOpen = true;
		else if (!g_rt.songFiles.empty()) g_rt.selectedSongIdx = (g_rt.selectedSongIdx + 1u) % g_rt.songFiles.size();
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnBack) {
		if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			g_rt.selectedSongIdx = (g_rt.selectedSongIdx + g_rt.songFiles.size() - 1u) % g_rt.songFiles.size();
		} else {
			g_rt.browserOpen = false;
		}
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnSelectEnc && g_rt.browserOpen) {
		loadSongByIndex(g_rt.selectedSongIdx);
		return;
	}
	if (code == kBtnSave) {
		auto saved = g_rt.shell->saveSongSandboxed(g_rt.activeSongPath, g_rt.storage);
		setPopup(saved ? "SAVED SANDBOX" : "SAVE ERR");
		return;
	}
	if (code == kBtnTriplets || (g_rt.shiftHeld && code == kBtnRecord)) {
		g_rt.stutterActive = !g_rt.stutterActive;
		(void)g_rt.shell->enqueueIsrCommand(platform::SetStutterCmd{g_rt.stutterActive, 64u});
		g_rt.oledDirty = true;
	}
}

void pollHardwareEncoders() {
	g_rt.encoders.samplePins();
	if (!g_rt.shell) return;
	const auto d = g_rt.encoders.consumeDeltas();

	if (d.select != 0) {
		if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			const int n = static_cast<int>(g_rt.songFiles.size());
			g_rt.selectedSongIdx = static_cast<std::size_t>((static_cast<int>(g_rt.selectedSongIdx) + (d.select % n) + n) % n);
		} else if (g_rt.shell->hydratedTrackCount() > 0u) {
			const int n = static_cast<int>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
			g_rt.selectedTrackIdx = static_cast<uint8_t>((static_cast<int>(g_rt.selectedTrackIdx) + (d.select % n) + n) % n);
		}
		g_rt.oledDirty = true;
	}
	if (d.scrollY != 0 && g_rt.shell->hydratedTrackCount() > 0u) {
		const int n = static_cast<int>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
		g_rt.selectedTrackIdx = static_cast<uint8_t>((static_cast<int>(g_rt.selectedTrackIdx) + (d.scrollY % n) + n) % n);
	}
	if (d.tempo != 0) {
		const int step = g_rt.shiftHeld ? 5 : 1;
		const auto nextBpm = static_cast<uint16_t>(std::clamp<int>(static_cast<int>(g_rt.shell->currentBpm()) + d.tempo * step, 20, 300));
		(void)g_rt.shell->enqueueIsrCommand(platform::SetTempoBpmCmd{nextBpm});
		g_rt.oledDirty = true;
	}
	if (d.mod0 != 0 || d.mod1 != 0) {
		if (auto tid = g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)) {
			const float nextCut = std::clamp(g_rt.shell->trackCutoffNormalized(g_rt.selectedTrackIdx) + static_cast<float>(d.mod0) * 0.015f, 0.04f, 0.98f);
			const float nextRes = std::clamp(g_rt.shell->trackResonanceNormalized(g_rt.selectedTrackIdx) + static_cast<float>(d.mod1) * 0.015f, 0.0f, 0.90f);
			if (g_rt.shiftHeld) (void)g_rt.shell->enqueueIsrCommand(platform::AdjustTrackFxCmd{tid->value(), nextCut * 0.8f, nextRes * 0.8f});
			else (void)g_rt.shell->enqueueIsrCommand(platform::SetTrackFilterCmd{tid->value(), nextCut, nextRes});
		}
	}
}

void pollDinMidiBridge() {
	if (!g_rt.shell) return;
	std::array<io::DinMidiEvent, 8> events{};
	const std::size_t count = deluge::firmware::rza1::pollDinMidiInput(g_rt.midiInParser, events.data(), events.size());
	const uint32_t activeTid = g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)
		? g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)->value() : 1u;

	for (std::size_t i = 0; i < count; ++i) {
		const auto& ev = events[i];
		if (ev.kind == io::DinMidiEventKind::NoteOn) {
			(void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOnCmd{activeTid, ev.data1, ev.data2});
		} else if (ev.kind == io::DinMidiEventKind::NoteOff) {
			(void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOffCmd{activeTid, ev.data1});
		} else if (ev.kind == io::DinMidiEventKind::Start || ev.kind == io::DinMidiEventKind::Continue) {
			(void)g_rt.shell->enqueueIsrCommand(platform::StartTransportCmd{});
			g_rt.oledDirty = true;
		} else if (ev.kind == io::DinMidiEventKind::Stop) {
			(void)g_rt.shell->enqueueIsrCommand(platform::StopTransportCmd{});
			g_rt.oledDirty = true;
		}
	}

	const bool playing = g_rt.shell->transportPlaying();
	if (playing && !g_rt.lastTransportPlaying) {
		deluge::firmware::rza1::sendDinMidiRealtimeByte(0xFAu);
		g_rt.lastMidiClockTick = g_rt.shell->transportTick().value();
	} else if (!playing && g_rt.lastTransportPlaying) {
		deluge::firmware::rza1::sendDinMidiRealtimeByte(0xFCu);
	}
	g_rt.lastTransportPlaying = playing;
	if (playing) {
		const uint64_t nowTick = g_rt.shell->transportTick().value();
		for (uint8_t pulses = 0u; g_rt.lastMidiClockTick < nowTick && pulses < 4u; ++pulses) {
			++g_rt.lastMidiClockTick;
			deluge::firmware::rza1::sendDinMidiRealtimeByte(0xF8u);
		}
	}
}

void pollPicAndOledHandshake() {
	oledRoutine();
	if (g_rt.oledTimerPending && static_cast<int16_t>(*TCNT[TIMER_SYSTEM_SLOW] - g_rt.oledTimerDue) >= 0) {
		g_rt.oledTimerPending = false;
		oledLowLevelTimerCallback();
	}
	char raw = 0;
	for (int i = 0; i < 16 && uartGetChar(UART_ITEM_PIC, &raw); ++i) {
		const uint8_t value = static_cast<uint8_t>(raw);
		if (static_cast<int>(value) == oledWaitingForMessage) {
			g_rt.oledTimerPending = true;
			g_rt.oledTimerDue = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(3u));
		} else if (value == kPicRespNextPadOff) {
			g_rt.nextEventIsPress = false;
		} else if (value == kPicRespNoPresses) {
			g_rt.nextEventIsPress = true;
			g_rt.shiftHeld = false;
			if (g_rt.shell) (void)g_rt.shell->enqueueIsrCommand(platform::ReleaseAllAuditionCmd{});
		} else if (value < kPicPadButtonsEnd) {
			const bool isPress = g_rt.nextEventIsPress;
			g_rt.nextEventIsPress = true;
			if (auto pad = ui::decodePicPadByte(value)) handlePadEvent(*pad, isPress);
			else if (value == kBtnShift) g_rt.shiftHeld = isPress;
			else if (isPress) handleButtonPress(value);
		}
	}
	uartFlushIfNotSending(UART_ITEM_PIC);
}

void pollSlowHousekeeping() noexcept {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	if (static_cast<uint16_t>(now - g_rt.lastSlowTick50ms) < msToSlowTimerCount(50u)) return;
	g_rt.lastSlowTick50ms = now;
	disk_timerproc(50u);
	deluge::firmware::rza1::updateSpeakerJackRouting();
	if (g_rt.popupActive && static_cast<int16_t>(now - g_rt.popupExpireTick) >= 0) {
		g_rt.popupActive = false;
		g_rt.oledDirty = true;
	}
}

bool isOledDmaBusIdle() noexcept {
	return !spiBusCurrentlySending && (oledFrameQueueReadPos == oledFrameQueueWritePos)
	    && (oledWaitingForMessage == OLED_MESSAGE_NONE) && (oledPendingMessageToSend == 0) && !g_rt.oledTimerPending;
}

void renderOledFrameAndEnqueue() {
	if (g_rt.browserOpen) {
		std::vector<std::string_view> names;
		names.reserve(g_rt.songFiles.size());
		for (const auto& s : g_rt.songFiles) names.emplace_back(s);
		ui::renderOledSongBrowser(g_rt.oledFb, names, g_rt.selectedSongIdx);
	} else {
		ui::OledStatusSnapshot snap{};
		snap.songName = g_rt.activeSongName;
		snap.bpm = g_rt.shell ? g_rt.shell->currentBpm() : 120u;
		snap.trackCount = g_rt.shell ? static_cast<uint8_t>(g_rt.shell->hydratedTrackCount()) : 0u;
		snap.activeSection = g_rt.shell && g_rt.shell->activeSection()
			? static_cast<uint8_t>(g_rt.shell->activeSection()->value()) : 0u;
		snap.playing = g_rt.shell && g_rt.shell->transportPlaying();
		snap.stutterActive = g_rt.stutterActive;
		snap.sdMounted = g_rt.storage.isMounted();
		snap.maxIsrUs = g_rt.audioPump.maxIsrUs();
		snap.xrunCount = g_rt.audioPump.xrunCount();
		if (g_rt.popupActive) snap.popupNotice = g_rt.popupNotice;
		ui::renderOledStatusScreen(g_rt.oledFb, snap);
	}

	auto& dst = g_rt.oledDmaBufs[g_rt.oledBufIndex];
	std::memcpy(dst.data(), g_rt.oledFb.data(), dst.size());
	enqueueOLEDFrame(dst.data());
	g_rt.oledBufIndex ^= 1u;
}

void refreshOledAndPadFrame() {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	const bool periodicDue = static_cast<uint16_t>(now - g_rt.lastUiRefreshTick) >= msToSlowTimerCount(120u);
	if (!g_rt.oledDirty && !periodicDue) return;

	// Never mutate an OLED DMA buffer while RSPI0 DMA, oledFrameQueue, or the PIC handshake owns it.
	// If busy, keep oledDirty = true so the next idle pass flushes the freshest coalesced UI state.
	if (isOledDmaBusIdle()) {
		g_rt.lastUiRefreshTick = now;
		g_rt.oledDirty = false;
		renderOledFrameAndEnqueue();
	} else {
		g_rt.oledDirty = true;
		return;
	}

	ui::PadGridSessionSnapshot gridSnap{};
	gridSnap.trackCount = g_rt.shell ? static_cast<uint8_t>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u)) : 0u;
	gridSnap.selectedTrack = g_rt.selectedTrackIdx;
	gridSnap.activeSection = g_rt.shell && g_rt.shell->activeSection()
		? static_cast<uint8_t>(g_rt.shell->activeSection()->value()) : 0u;
	gridSnap.playheadCol = g_rt.shell ? static_cast<uint8_t>((g_rt.shell->transportTick().value() / 6u) & 15u) : 0u;
	gridSnap.playing = g_rt.shell && g_rt.shell->transportPlaying();
	gridSnap.browserOpen = g_rt.browserOpen;
	for (std::size_t y = 0; y < gridSnap.trackCount; ++y) {
		gridSnap.trackMuted[y] = g_rt.shell->isTrackMuted(y);
		gridSnap.trackIsKit[y] = (g_rt.shell->hydratedEngineKind(y) == platform::HydratedEngineKind::SampleKit);
		gridSnap.activeStepMask[y] = g_rt.shell->trackStepMask16(y);
	}
	ui::renderPadGridSession(g_rt.padGrid, gridSnap);

	const bool playing = g_rt.shell && g_rt.shell->transportPlaying();
	bufferPICUart(static_cast<uint8_t>((playing ? kPicSetLedOn : kPicSetLedOff) + kLedPlay));
	bufferPICUart(static_cast<uint8_t>((g_rt.browserOpen ? kPicSetLedOn : kPicSetLedOff) + kLedLoad));
	uartFlushIfNotSending(UART_ITEM_PIC);
}

void streamPadGridLeds() noexcept {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	if (static_cast<uint16_t>(now - g_rt.lastPadStreamTick) < msToSlowTimerCount(8u)) return;
	g_rt.lastPadStreamTick = now;
	g_rt.nextPadColPair = deluge::firmware::rza1::streamNextPadColumnPairToPic(g_rt.padGrid, g_rt.nextPadColPair, 56u);
}

void mountSdAndLoadInitialSong() {
	if (g_rt.storage.mount()) {
		if (auto songs = g_rt.storage.listXmlFiles("/SONGS"); songs && !songs->empty()) {
			g_rt.songFiles = std::move(*songs);
			loadSongByIndex(0u);
			if (g_rt.shell) return;
		}
	}
	g_rt.shell = buildBuiltInDemoShell();
	g_rt.activeSongName = g_rt.storage.isMounted() ? "NO /SONGS XML" : "NO SD - DEMO";
	g_rt.oledDirty = true;
}

} // namespace

extern "C" void deluge_ddd_audio_pump(void) {
	g_rt.audioPump.pump(g_rt.shell.get());
	g_rt.encoders.samplePins();
}

extern "C" void deluge_ddd_on_sd_ejected(void) {
	g_rt.storage.markEjected();
	g_rt.oledDirty = true;
}

extern "C" int main(void) {
	deluge::firmware::rza1::initBoardClocksUartAndSdPins();
	ENABLE_ALL_INTERRUPTS();
	deluge::firmware::rza1::initBoardOledAndAudioHardware();
	g_rt.audioPump.reset();
	g_rt.encoders.init();
	L2CacheUnlockData();

	mountSdAndLoadInitialSong();
	refreshOledAndPadFrame();

	for (;;) {
		g_rt.audioPump.pump(g_rt.shell.get());
		pollHardwareEncoders();
		pollPicAndOledHandshake();
		pollDinMidiBridge();
		pollSlowHousekeeping();
		refreshOledAndPadFrame();
		streamPadGridLeds();
	}
}
