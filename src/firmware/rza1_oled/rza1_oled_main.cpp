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
#include "rza1_hardware_io.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

extern "C" {
#include "OSLikeStuff/timers_interrupts/timers_interrupts.h"
#include "RZA1/cache/cache.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
#include "RZA1/intc/devdrv_intc.h"
#include "RZA1/mtu/mtu.h"
#include "RZA1/oled/oled_low_level.h"
#include "RZA1/rspi/rspi.h"
#include "RZA1/ssi/ssi.h"
#include "RZA1/system/iodefines/dmac_iodefine.h"
#include "RZA1/system/iodefines/rspi_iodefine.h"
#include "RZA1/uart/sio_char.h"
#include "definitions.h"
#include "deluge/drivers/dmac/dmac.h"
#include "deluge/drivers/mtu/mtu.h"
#include "deluge/drivers/oled/oled.h"
#include "deluge/drivers/rspi/rspi.h"
#include "deluge/drivers/ssi/ssi.h"
#include "deluge/drivers/uart/uart.h"
#include "deluge/util/cfunctions.h"

extern void disk_timerproc(unsigned int msPassed);
}

namespace {

namespace core = deluge::core;
namespace audio = deluge::audio;
namespace io = deluge::adapters::io;
namespace platform = deluge::adapters::platform;
namespace ui = deluge::adapters::ui;
using deluge::firmware::rza1::FatFsSandboxedStorageBackend;
using deluge::firmware::rza1::HardwareEncoderBank;

// Deluge 144-pad / OLED hardware pin coordinates (from definitions_cxx.hpp)
constexpr uint8_t kCodecPort = 6, kCodecPin = 12;
constexpr uint8_t kSpeakerPort = 4, kSpeakerPin = 1;
constexpr uint8_t kHeadphonePort = 6, kHeadphonePin = 5;
constexpr uint8_t kLineOutLPort = 6, kLineOutLPin = 3;
constexpr uint8_t kLineOutRPort = 6, kLineOutRPin = 4;
constexpr uint8_t kBatteryLedPort = 1, kBatteryLedPin = 1;
constexpr uint8_t kSyncedLedPort = 6, kSyncedLedPin = 7;
constexpr uint8_t kSpiClkPort = 6, kSpiClkPin = 0;
constexpr uint8_t kSpiSslPort = 6, kSpiSslPin = 1;
constexpr uint8_t kSpiMosiPort = 6, kSpiMosiPin = 2;

// PIC protocol bytes (matching src/deluge/drivers/pic/pic.h)
constexpr uint8_t kPicSetDebounce = 18;
constexpr uint8_t kPicSetRefreshTime = 19;
constexpr uint8_t kPicResendButtons = 22;
constexpr uint8_t kPicSetFlashLen = 23;
constexpr uint8_t kPicSetLedOff = 152;
constexpr uint8_t kPicSetLedOn = 188;
constexpr uint8_t kPicSetUartSpeed = 225;
constexpr uint8_t kPicSetMinIrqInterval = 244;
constexpr uint8_t kPicEnableOled = 247;
constexpr uint8_t kPicSelectOled = 248;
constexpr uint8_t kPicDeselectOled = 249;
constexpr uint8_t kPicSetDcLow = 250;
constexpr uint8_t kPicRespNextPadOff = 252;
constexpr uint8_t kPicRespNoPresses = 254;
constexpr uint8_t kPicPadButtonsEnd = 180;
constexpr uint32_t kPicPadsBaudHz = 200000u;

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
	std::unique_ptr<platform::DelugeApplicationShell> shell;

	std::vector<std::string> songFiles;
	std::size_t selectedSongIdx{0};
	std::string activeSongName{"DEMO SYNTH"};
	std::string activeSongPath{"/SONGS/DEMO.XML"};
	std::string popupNotice;
	uint16_t popupExpireTick{0};
	bool popupActive{false};
	bool browserOpen{false};
	bool stutterActive{false};
	bool shiftHeld{false};
	bool nextEventIsPress{true};

	// Audio DMA pump state (128-frame stereo Q31 into ssiTxBuffer uncached mirror)
	int32_t* audioWritePtr{nullptr};
	std::array<float, platform::DelugeApplicationShell::kHardwareBlockFrames> mixL{};
	std::array<float, platform::DelugeApplicationShell::kHardwareBlockFrames> mixR{};
	uint32_t maxIsrUs{0};
	uint32_t xrunCount{0};

	// Double-buffered 32-byte-aligned 768-byte SSD1309 OLED frames
	alignas(32) std::array<uint8_t, ui::OledFramebuffer::kByteSize> oledDmaBufs[2]{};
	uint8_t oledBufIndex{0};
	ui::OledFramebuffer oledFb{};
	bool oledDirty{true};
	bool oledTimerPending{false};
	uint16_t oledTimerDue{0};
	uint16_t lastSlowTick50ms{0};
	uint16_t lastUiRefreshTick{0};

	// RGB 18x8 pad grid, 6 hardware encoders, and 5-pin DIN MIDI state
	ui::PadGridRgbFrame padGrid{};
	std::array<uint16_t, ui::PadGridRgbFrame::kRows> trackStepMask{};
	std::size_t nextPadColPair{0};
	uint8_t selectedTrackIdx{0};
	uint16_t lastPadStreamTick{0};
	HardwareEncoderBank encoders{};
	io::DinMidiByteParser midiInParser{};
	uint64_t lastMidiClockTick{0};
	bool lastTransportPlaying{false};
};

FirmwareRuntime g_rt;

void picSendByte(uint8_t byte) noexcept {
	bufferPICUart(byte);
}

void picSendPair(uint8_t cmd, uint8_t arg) noexcept {
	bufferPICUart(cmd);
	bufferPICUart(arg);
}

void setPopup(std::string_view text) {
	g_rt.popupNotice = std::string(text);
	g_rt.popupActive = true;
	g_rt.popupExpireTick = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SLOW] + msToSlowTimerCount(1800u));
	g_rt.oledDirty = true;
}

void initClocksUartAndSdPins() noexcept {
	// SSI0 I2S pins
	setPinMux(7, 11, 6);
	setPinMux(6, 9, 3);
	setPinMux(6, 10, 3);
	setPinMux(6, 8, 3);
	setPinMux(6, 11, 3);

	mtuEnableAccess();
	setupRunningClock(TIMER_SYSTEM_SLOW, 1024);     // ~33 ticks/ms
	setupRunningClock(TIMER_SYSTEM_FAST, 64);       // 528 ticks/ms
	setupRunningClock(TIMER_SYSTEM_SUPERFAST, 1);   // 33.792 ticks/us

	// MIDI UART (31250 baud)
	uartInit(UART_ITEM_MIDI, 31250u);
	setPinMux(6, 15, 5);
	setPinMux(6, 14, 5);

	// PIC UART (starts at 31250, upgraded to 200kHz after PIC command)
	uartInit(UART_ITEM_PIC, UART_INITIAL_SPEED_PIC_PADS_HZ);
	setPinMux(3, 15, 5);
	setPinMux(1, 9, 3);
	initUartDMA();

	// SDHI port 1 pins
	for (uint8_t pin = 0; pin <= 7; ++pin) {
		setPinMux(7, pin, 3);
	}
}

void initOledAndAudioHardware() noexcept {
	picSendByte(kPicEnableOled);
	picSendPair(kPicSetDebounce, 20u);
	picSendPair(kPicSetRefreshTime, 23u);
	picSendPair(kPicSetMinIrqInterval, 8u);
	picSendPair(kPicSetFlashLen, 6u);
	const uint8_t picSpeedArg = static_cast<uint8_t>((4000000.0f / static_cast<float>(kPicPadsBaudHz)) - 0.5f);
	picSendPair(kPicSetUartSpeed, picSpeedArg);
	uartFlushIfNotSending(UART_ITEM_PIC);

	setOutputState(kBatteryLedPort, kBatteryLedPin, 1);
	setPinAsOutput(kBatteryLedPort, kBatteryLedPin);
	setOutputState(kSyncedLedPort, kSyncedLedPin, 0);
	setPinAsOutput(kSyncedLedPort, kSyncedLedPin);

	setPinAsOutput(kCodecPort, kCodecPin);
	setOutputState(kCodecPort, kCodecPin, 0);
	setPinAsOutput(kSpeakerPort, kSpeakerPin);
	setOutputState(kSpeakerPort, kSpeakerPin, 0);
	setPinAsInput(kHeadphonePort, kHeadphonePin);
	setPinAsInput(kLineOutLPort, kLineOutLPin);
	setPinAsInput(kLineOutRPort, kLineOutRPin);

	// RSPI0 @ 10 MHz (SSD1309 datasheet spec)
	R_RSPI_Create(SPI_CHANNEL_OLED_MAIN, 10000000u, 0u, 32u);
	R_RSPI_Start(SPI_CHANNEL_OLED_MAIN);
	setPinMux(kSpiClkPort, kSpiClkPin, 3);
	setPinMux(kSpiMosiPort, kSpiMosiPin, 3);
	setOutputState(kSpiSslPort, kSpiSslPin, true);
	setPinAsOutput(kSpiSslPort, kSpiSslPin);

	setupSPIInterrupts();
	oledDMAInit();

	RSPI0.SPDCR = 0x20u;
	RSPI0.SPCMD0 = 0b0000011100000010u;
	RSPI0.SPBFCR.BYTE = 0b01100000u;
	picSendByte(kPicSetDcLow);
	picSendByte(kPicEnableOled);
	picSendByte(kPicSelectOled);
	uartFlushIfNotSending(UART_ITEM_PIC);
	delayMS(5u);
	oledMainInit();
	picSendByte(kPicDeselectOled);
	uartFlushIfNotSending(UART_ITEM_PIC);

	// Wait for PIC TX flush before switching to 200 kHz full speed
	while (uartItems[UART_ITEM_PIC].txSending || uartGetTxBufferFullnessByItem(UART_ITEM_PIC) != 0) {
		__asm__ volatile("nop");
	}
	uartSetBaudRate(UART_CHANNEL_PIC, kPicPadsBaudHz);

	// Clear SSI TX buffer, start SSI0 I2S DMA, and enable audio codec
	for (int32_t* p = getTxBufferStart(); p < getTxBufferEnd(); ++p) {
		*p = 0;
	}
	g_rt.audioWritePtr = getTxBufferStart();
	ssiInit(0u, 1u);
	setOutputState(kCodecPort, kCodecPin, 1);

	picSendByte(kPicResendButtons);
	uartFlushIfNotSending(UART_ITEM_PIC);
}

int32_t floatToQ31(float sample) noexcept {
	const float clamped = std::clamp(sample, -0.99999f, 0.99999f);
	return static_cast<int32_t>(clamped * 2147483647.0f);
}

void pumpSsiAudioDma() noexcept {
	if (!g_rt.shell || g_rt.audioWritePtr == nullptr) {
		return;
	}
	int32_t* const txStart = getTxBufferStart();
	int32_t* const txEnd = getTxBufferEnd();
	auto* const dmaPlace = static_cast<int32_t*>(getTxBufferCurrentPlace());
	const std::ptrdiff_t bufWords = txEnd - txStart; // 128 frames * 2 channels = 256 words
	std::ptrdiff_t freeWords = dmaPlace - g_rt.audioWritePtr;
	if (freeWords < 0) {
		freeWords += bufWords;
	}
	const std::size_t freeFrames = static_cast<std::size_t>(freeWords / 2);
	if (freeFrames < 32u) {
		return;
	}
	if (freeFrames >= static_cast<std::size_t>(SSI_TX_BUFFER_NUM_SAMPLES - 8)) {
		++g_rt.xrunCount;
	}
	const std::size_t framesToRender = std::min<std::size_t>(freeFrames, 64u);

	const uint16_t t0 = *TCNT[TIMER_SYSTEM_SUPERFAST];
	audio::StereoBufferView view{
	    std::span<float>(g_rt.mixL.data(), framesToRender),
	    std::span<float>(g_rt.mixR.data(), framesToRender),
	};
	(void)g_rt.shell->processAudioIsrBlock(view);
	const uint16_t elapsedTicks = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SUPERFAST] - t0);
	const uint32_t elapsedUs = superfastTimerCountToUS(elapsedTicks);
	if (elapsedUs > g_rt.maxIsrUs) {
		g_rt.maxIsrUs = elapsedUs;
	}

	int32_t* dst = g_rt.audioWritePtr;
	for (std::size_t i = 0; i < framesToRender; ++i) {
		*dst++ = floatToQ31(g_rt.mixL[i]);
		*dst++ = floatToQ31(g_rt.mixR[i]);
		if (dst >= txEnd) {
			dst = txStart;
		}
	}
	g_rt.audioWritePtr = dst;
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
	if (!proj) {
		return nullptr;
	}
	deluge::adapters::persistence::ImportedPatchSummary patch{};
	patch.name = "DemoSaw";
	patch.osc1Type = "saw";

	auto shell = platform::DelugeApplicationShell::create(
	    std::move(*proj), {patch}, *SampleRate::create(44100u), *BPM::create(120u),
	    *TicksPerQuarter::create(24u));
	if (!shell) {
		return nullptr;
	}
	return std::make_unique<platform::DelugeApplicationShell>(std::move(*shell));
}

void rebuildTrackStepMasks() noexcept {
	g_rt.trackStepMask.fill(0u);
	if (!g_rt.shell) return;
	const auto& tracks = g_rt.shell->project().tracks();
	const std::size_t rows = std::min<std::size_t>(tracks.size(), ui::PadGridRgbFrame::kRows);
	for (std::size_t y = 0; y < rows; ++y) {
		uint16_t mask = 0u;
		for (const auto& cd : tracks[y].clips()) {
			if (const auto* sc = std::get_if<core::SynthClip>(&cd)) {
				const uint64_t loopLen = std::max<uint64_t>(1u, sc->clip.loopLength().value());
				for (const auto& n : sc->clip.notes()) {
					const std::size_t col = static_cast<std::size_t>((n.onset().value() * 16u) / loopLen) & 15u;
					mask |= static_cast<uint16_t>(1u << col);
				}
			} else if (const auto* kc = std::get_if<core::KitClip>(&cd)) {
				const uint64_t loopLen = std::max<uint64_t>(1u, kc->loopLength().value());
				for (const auto& r : kc->rows()) {
					for (const auto& n : r.notes()) {
						const std::size_t col = static_cast<std::size_t>((n.onset().value() * 16u) / loopLen) & 15u;
						mask |= static_cast<uint16_t>(1u << col);
					}
				}
			}
		}
		g_rt.trackStepMask[y] = mask;
	}
}

void loadSongByIndex(std::size_t index) {
	if (index >= g_rt.songFiles.size()) {
		return;
	}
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
	rebuildTrackStepMasks();
	setPopup("LOADED");
}

void handlePadEvent(ui::PicPadCoord pad, bool isPress) {
	if (!g_rt.shell) return;
	if (pad.x == 16u) {
		if (isPress && pad.y < g_rt.shell->hydratedTrackCount()) {
			if (auto tid = g_rt.shell->trackIdAt(pad.y)) {
				const bool nextMute = !g_rt.shell->isTrackMuted(pad.y);
				(void)g_rt.shell->enqueueIsrCommand(
				    platform::IsrCommand{platform::IsrCommandKind::SetTrackMute, tid->value(), 0u, nextMute});
				g_rt.oledDirty = true;
			}
		}
		return;
	}
	if (pad.x == 17u) {
		if (isPress && pad.y < 4u) {
			(void)g_rt.shell->enqueueIsrCommand(
			    platform::IsrCommand{platform::IsrCommandKind::LaunchSection, pad.y, 0u, false});
			g_rt.oledDirty = true;
		}
		return;
	}
	if (pad.y < g_rt.shell->hydratedTrackCount()) {
		g_rt.selectedTrackIdx = pad.y;
		if (auto tid = g_rt.shell->trackIdAt(pad.y)) {
			const bool isKit = g_rt.shell->hydratedEngineKind(pad.y) == platform::HydratedEngineKind::SampleKit;
			const uint8_t pitch = isKit ? static_cast<uint8_t>(36u + (pad.x & 7u)) : static_cast<uint8_t>(48u + pad.x);
			const auto kind = isPress ? platform::IsrCommandKind::AuditionNoteOn : platform::IsrCommandKind::AuditionNoteOff;
			const uint64_t arg = isPress ? ((105ULL << 8u) | pitch) : pitch;
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{kind, tid->value(), arg, false});
		}
	}
}

void pollHardwareEncoders() {
	g_rt.encoders.samplePins();
	if (!g_rt.shell) return;
	const auto d = g_rt.encoders.consumeDeltas();

	if (d.select != 0) {
		if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			const std::size_t n = g_rt.songFiles.size();
			const int next = (static_cast<int>(g_rt.selectedSongIdx) + d.select % static_cast<int>(n) + static_cast<int>(n)) % static_cast<int>(n);
			g_rt.selectedSongIdx = static_cast<std::size_t>(next);
		} else if (g_rt.shell->hydratedTrackCount() > 0u) {
			const int n = static_cast<int>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
			const int next = (static_cast<int>(g_rt.selectedTrackIdx) + d.select % n + n) % n;
			g_rt.selectedTrackIdx = static_cast<uint8_t>(next);
		}
		g_rt.oledDirty = true;
	}
	if (d.scrollY != 0 && g_rt.shell->hydratedTrackCount() > 0u) {
		const int n = static_cast<int>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
		g_rt.selectedTrackIdx = static_cast<uint8_t>((static_cast<int>(g_rt.selectedTrackIdx) + d.scrollY + n) % n);
	}
	if (d.tempo != 0) {
		const int step = g_rt.shiftHeld ? 5 : 1;
		const int nextBpm = std::clamp<int>(static_cast<int>(g_rt.shell->currentBpm()) + d.tempo * step, 20, 300);
		(void)g_rt.shell->enqueueIsrCommand(
		    platform::IsrCommand{platform::IsrCommandKind::SetTempoBpm, static_cast<uint32_t>(nextBpm), 0u, false});
		g_rt.oledDirty = true;
	}
	if (d.mod0 != 0 || d.mod1 != 0) {
		if (auto tid = g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)) {
			const float curCut = g_rt.shell->trackCutoffNormalized(g_rt.selectedTrackIdx);
			const float curRes = g_rt.shell->trackResonanceNormalized(g_rt.selectedTrackIdx);
			const float nextCut = std::clamp(curCut + static_cast<float>(d.mod0) * 0.015f, 0.04f, 0.98f);
			const float nextRes = std::clamp(curRes + static_cast<float>(d.mod1) * 0.015f, 0.0f, 0.90f);
			const uint64_t arg = (static_cast<uint64_t>(nextRes * 1000.0f) << 16u) |
			                     static_cast<uint64_t>(nextCut * 1000.0f);
			const auto kind = g_rt.shiftHeld ? platform::IsrCommandKind::AdjustTrackFx : platform::IsrCommandKind::SetTrackFilter;
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{kind, tid->value(), arg, false});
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
			const uint64_t arg = (static_cast<uint64_t>(ev.data2) << 8u) | ev.data1;
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{platform::IsrCommandKind::AuditionNoteOn, activeTid, arg, false});
		} else if (ev.kind == io::DinMidiEventKind::NoteOff) {
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{platform::IsrCommandKind::AuditionNoteOff, activeTid, ev.data1, false});
		} else if (ev.kind == io::DinMidiEventKind::Start || ev.kind == io::DinMidiEventKind::Continue) {
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{platform::IsrCommandKind::StartTransport, 0u, 0u, false});
			g_rt.oledDirty = true;
		} else if (ev.kind == io::DinMidiEventKind::Stop) {
			(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{platform::IsrCommandKind::StopTransport, 0u, 0u, false});
			g_rt.oledDirty = true;
		}
	}

	// 5-pin DIN MIDI Clock Out (24 PPQN + Start 0xFA / Stop 0xFC)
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
		uint8_t pulses = 0u;
		while (g_rt.lastMidiClockTick < nowTick && pulses < 4u) {
			++g_rt.lastMidiClockTick;
			++pulses;
			deluge::firmware::rza1::sendDinMidiRealtimeByte(0xF8u);
		}
	}
}

void handleButtonPress(uint8_t code) {
	if (!g_rt.shell) {
		return;
	}
	if (code == kBtnPlay) {
		const auto kind = g_rt.shell->transportPlaying()
		    ? platform::IsrCommandKind::StopTransport
		    : platform::IsrCommandKind::StartTransport;
		(void)g_rt.shell->enqueueIsrCommand(platform::IsrCommand{kind, 0u, 0u, false});
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnLoad) {
		if (!g_rt.browserOpen) {
			g_rt.browserOpen = true;
		} else if (!g_rt.songFiles.empty()) {
			g_rt.selectedSongIdx = (g_rt.selectedSongIdx + 1u) % g_rt.songFiles.size();
		}
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnBack) {
		if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			g_rt.selectedSongIdx =
			    (g_rt.selectedSongIdx + g_rt.songFiles.size() - 1u) % g_rt.songFiles.size();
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
		(void)g_rt.shell->enqueueIsrCommand(
		    platform::IsrCommand{platform::IsrCommandKind::SetStutter, 0u, 0u, g_rt.stutterActive});
		g_rt.oledDirty = true;
	}
}

void pollPicAndOledHandshake() {
	oledRoutine();
	if (g_rt.oledTimerPending) {
		if (static_cast<int16_t>(*TCNT[TIMER_SYSTEM_SLOW] - g_rt.oledTimerDue) >= 0) {
			g_rt.oledTimerPending = false;
			oledLowLevelTimerCallback();
		}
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
		} else if (value < kPicPadButtonsEnd) {
			const bool isPress = g_rt.nextEventIsPress;
			g_rt.nextEventIsPress = true;
			if (auto pad = ui::decodePicPadByte(value)) {
				handlePadEvent(*pad, isPress);
			} else if (value == kBtnShift) {
				g_rt.shiftHeld = isPress;
			} else if (isPress) {
				handleButtonPress(value);
			}
		}
	}
	uartFlushIfNotSending(UART_ITEM_PIC);
}

void pollAudioJacksAndDiskTimer() noexcept {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	if (static_cast<uint16_t>(now - g_rt.lastSlowTick50ms) < msToSlowTimerCount(50u)) {
		return;
	}
	g_rt.lastSlowTick50ms = now;
	disk_timerproc(50u);

	const bool outL = readInput(kLineOutLPort, kLineOutLPin) != 0u;
	const bool outR = readInput(kLineOutRPort, kLineOutRPin) != 0u;
	const bool hp = readInput(kHeadphonePort, kHeadphonePin) != 0u;
	setOutputState(kSpeakerPort, kSpeakerPin, (!hp && !outL && !outR) ? 1 : 0);

	if (g_rt.popupActive && static_cast<int16_t>(now - g_rt.popupExpireTick) >= 0) {
		g_rt.popupActive = false;
		g_rt.oledDirty = true;
	}
}

void refreshOledAndButtonLeds() {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	if (!g_rt.oledDirty && static_cast<uint16_t>(now - g_rt.lastUiRefreshTick) < msToSlowTimerCount(120u)) {
		return;
	}
	g_rt.lastUiRefreshTick = now;
	g_rt.oledDirty = false;

	if (g_rt.browserOpen) {
		std::vector<std::string_view> names;
		names.reserve(g_rt.songFiles.size());
		for (const auto& s : g_rt.songFiles) {
			names.emplace_back(s);
		}
		ui::renderOledSongBrowser(g_rt.oledFb, names, g_rt.selectedSongIdx);
	} else {
		ui::OledStatusSnapshot snap{};
		snap.songName = g_rt.activeSongName;
		snap.bpm = g_rt.shell ? g_rt.shell->currentBpm() : 120u;
		snap.trackCount = g_rt.shell ? static_cast<uint8_t>(g_rt.shell->hydratedTrackCount()) : 0u;
		snap.activeSection = g_rt.shell && g_rt.shell->activeSection()
		    ? static_cast<uint8_t>(g_rt.shell->activeSection()->value())
		    : 0u;
		snap.playing = g_rt.shell && g_rt.shell->transportPlaying();
		snap.stutterActive = g_rt.stutterActive;
		snap.sdMounted = g_rt.storage.isMounted();
		snap.maxIsrUs = g_rt.maxIsrUs;
		snap.xrunCount = g_rt.xrunCount;
		if (g_rt.popupActive) {
			snap.popupNotice = g_rt.popupNotice;
		}
		ui::renderOledStatusScreen(g_rt.oledFb, snap);
	}

	auto& dst = g_rt.oledDmaBufs[g_rt.oledBufIndex];
	std::memcpy(dst.data(), g_rt.oledFb.data(), dst.size());
	enqueueOLEDFrame(dst.data());
	g_rt.oledBufIndex ^= 1u;

	ui::PadGridSessionSnapshot gridSnap{};
	gridSnap.trackCount = g_rt.shell ? static_cast<uint8_t>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u)) : 0u;
	gridSnap.selectedTrack = g_rt.selectedTrackIdx;
	gridSnap.activeSection = g_rt.shell && g_rt.shell->activeSection()
	    ? static_cast<uint8_t>(g_rt.shell->activeSection()->value()) : 0u;
	gridSnap.playheadCol = g_rt.shell ? static_cast<uint8_t>((g_rt.shell->transportTick().value() / 6u) & 15u) : 0u;
	gridSnap.playing = g_rt.shell && g_rt.shell->transportPlaying();
	gridSnap.browserOpen = g_rt.browserOpen;
	gridSnap.activeStepMask = g_rt.trackStepMask;
	for (std::size_t y = 0; y < gridSnap.trackCount; ++y) {
		gridSnap.trackMuted[y] = g_rt.shell->isTrackMuted(y);
		gridSnap.trackIsKit[y] = (g_rt.shell->hydratedEngineKind(y) == platform::HydratedEngineKind::SampleKit);
	}
	ui::renderPadGridSession(g_rt.padGrid, gridSnap);

	const bool playing = g_rt.shell && g_rt.shell->transportPlaying();
	picSendByte(static_cast<uint8_t>((playing ? kPicSetLedOn : kPicSetLedOff) + kLedPlay));
	picSendByte(static_cast<uint8_t>((g_rt.browserOpen ? kPicSetLedOn : kPicSetLedOff) + kLedLoad));
	uartFlushIfNotSending(UART_ITEM_PIC);
}

void streamPadGridLeds() noexcept {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	if (static_cast<uint16_t>(now - g_rt.lastPadStreamTick) < msToSlowTimerCount(8u)) {
		return;
	}
	g_rt.lastPadStreamTick = now;
	g_rt.nextPadColPair = deluge::firmware::rza1::streamNextPadColumnPairToPic(g_rt.padGrid, g_rt.nextPadColPair, 56u);
}

void mountSdAndLoadInitialSong() {
	if (g_rt.storage.mount()) {
		if (auto songs = g_rt.storage.listXmlFiles("/SONGS"); songs && !songs->empty()) {
			g_rt.songFiles = std::move(*songs);
			loadSongByIndex(0u);
			if (g_rt.shell) {
				return;
			}
		}
	}
	g_rt.shell = buildBuiltInDemoShell();
	g_rt.activeSongName = g_rt.storage.isMounted() ? "NO /SONGS XML" : "NO SD - DEMO";
	rebuildTrackStepMasks();
	g_rt.oledDirty = true;
}

} // namespace

extern "C" void deluge_ddd_audio_pump(void) {
	pumpSsiAudioDma();
	g_rt.encoders.samplePins();
}

extern "C" void deluge_ddd_on_sd_ejected(void) {
	g_rt.storage.markEjected();
	g_rt.oledDirty = true;
}

extern "C" int main(void) {
	initClocksUartAndSdPins();
	ENABLE_ALL_INTERRUPTS();
	initOledAndAudioHardware();
	g_rt.encoders.init();
	L2CacheUnlockData();

	mountSdAndLoadInitialSong();
	refreshOledAndButtonLeds();

	for (;;) {
		pumpSsiAudioDma();
		pollHardwareEncoders();
		pollPicAndOledHandshake();
		pollDinMidiBridge();
		pollAudioJacksAndDiskTimer();
		refreshOledAndButtonLeds();
		streamPadGridLeds();
	}
}
