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

#include "deluge_ui_controller.hpp"
#include "din_midi_stream.hpp"
#include "fatfs_sandbox_storage.hpp"
#include "global_settings.hpp"
#include "midi_cc_clock_sync.hpp"
#include "oled_framebuffer.hpp"
#include "pad_grid_renderer.hpp"
#include "platform_shell.hpp"
#include "preset_browser.hpp"
#include "rza1_board_init.hpp"
#include "rza1_hardware_io.hpp"
#include "rza1_oled_dma.hpp"
#include "rza1_uart_dma.hpp"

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
#include "definitions.h"
#include "deluge/util/cfunctions.h"

extern void disk_timerproc(unsigned int msPassed);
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
constexpr uint8_t kBtnSong = buttonCode(7, 0);
constexpr uint8_t kBtnKeyboard = buttonCode(5, 2);
constexpr uint8_t kBtnAffectEntire = buttonCode(5, 1);

constexpr uint8_t kLedPlay = static_cast<uint8_t>(3u * 9u + 8u);
constexpr uint8_t kLedLoad = static_cast<uint8_t>(1u * 9u + 6u);

struct FirmwareRuntime final {
	FatFsSandboxedStorageBackend storage{};
	SsiAudioDmaPump audioPump{};
	HardwareEncoderBank encoders{};
	io::DinMidiByteParser midiInParser{};
	io::MidiCcLearnTable ccLearn{};
	io::ExternalMidiClockFollower clockFollower{};
	io::CvCalibrationProfile cvCal{};
	platform::GlobalSettings settings{};
	std::unique_ptr<platform::DelugeApplicationShell> shell;

	ui::DelugeUiController ui{};
	ui::OledMenuSnapshot menuParams{};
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

void applyMenuItemToShell(ui::OledMenuItemId item) {
	if (!g_rt.shell) return;
	const auto tid = g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)
		? g_rt.shell->trackIdAt(g_rt.selectedTrackIdx)->value() : 1u;
	const auto& p = g_rt.menuParams;
	if (item == ui::OledMenuItemId::LpfCutoff || item == ui::OledMenuItemId::LpfResonance
	    || item == ui::OledMenuItemId::HpfCutoff || item == ui::OledMenuItemId::HpfResonance) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetTrackDualFilterCmd{
			tid, static_cast<float>(p.lpfCutoff50) / 50.0f, static_cast<float>(p.lpfRes50) / 55.0f,
			static_cast<float>(p.hpfCutoff50) / 50.0f, static_cast<float>(p.hpfRes50) / 55.0f});
	} else if (item == ui::OledMenuItemId::UnisonNum || item == ui::OledMenuItemId::RingModMix
	           || item == ui::OledMenuItemId::Portamento) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetTrackSynthParamsCmd{
			tid, p.unisonNum, static_cast<float>(p.ringMod50) / 50.0f,
			static_cast<float>(p.portamento50) / 50.0f * 0.8f});
	} else if (item == ui::OledMenuItemId::DelaySend || item == ui::OledMenuItemId::ReverbSend) {
		(void)g_rt.shell->enqueueIsrCommand(platform::AdjustTrackFxCmd{
			tid, static_cast<float>(p.delaySend50) / 62.5f, static_cast<float>(p.reverbSend50) / 62.5f});
	} else if (item == ui::OledMenuItemId::SidechainSend) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetTrackSidechainCmd{
			tid, static_cast<float>(p.sidechainSend50) / 50.0f});
	} else if (item == ui::OledMenuItemId::ArpMode || item == ui::OledMenuItemId::ArpOctaves
	           || item == ui::OledMenuItemId::ArpRate) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetTrackArpCmd{
			tid, core::ArpConfig{p.arpMode, p.arpOctaves, p.arpRateTicks, 0.5f}});
	} else if (item == ui::OledMenuItemId::SwingAmount) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetSwingCmd{p.swingAmount, 6u});
	} else if (item == ui::OledMenuItemId::Metronome) {
		(void)g_rt.shell->enqueueIsrCommand(platform::SetMetronomeCmd{p.metronomeEnabled});
	} else if (item == ui::OledMenuItemId::ScalePreset || item == ui::OledMenuItemId::RootNote
	           || item == ui::OledMenuItemId::InKeyMode) {
		g_rt.ui.setScale(core::ScaleConfig{p.scalePreset, p.rootNote, 0x0AB5u, p.inKeyMode});
	}
}

void handlePadEvent(ui::PicPadCoord pad, bool isPress) {
	if (!g_rt.shell) return;
	const auto trackCount = static_cast<uint8_t>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
	const bool isKit = g_rt.shell->hydratedEngineKind(g_rt.selectedTrackIdx) == platform::HydratedEngineKind::SampleKit;
	const auto act = g_rt.ui.handlePad(pad, isPress, trackCount, isKit);
	if (const auto* m = std::get_if<ui::UiToggleTrackMute>(&act)) {
		if (auto tid = g_rt.shell->trackIdAt(m->trackIndex)) {
			(void)g_rt.shell->enqueueIsrCommand(
				platform::SetTrackMuteCmd{tid->value(), !g_rt.shell->isTrackMuted(m->trackIndex)});
			g_rt.oledDirty = true;
		}
	} else if (const auto* s = std::get_if<ui::UiLaunchSection>(&act)) {
		(void)g_rt.shell->enqueueIsrCommand(platform::LaunchSectionCmd{s->sectionId, 0u});
		g_rt.oledDirty = true;
	} else if (const auto* a = std::get_if<ui::UiAuditionPad>(&act)) {
		g_rt.selectedTrackIdx = a->trackIndex;
		if (auto tid = g_rt.shell->trackIdAt(a->trackIndex)) {
			const auto p = static_cast<uint8_t>(std::clamp<int32_t>(a->pitch, 0, 127));
			if (a->pressed) (void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOnCmd{tid->value(), p, 105u});
			else (void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOffCmd{tid->value(), p});
		}
	} else if (const auto* t = std::get_if<ui::UiToggleStep>(&act)) {
		(void)g_rt.shell->toggleClipStepLive(t->trackIndex, t->stepCol, t->pitch, 100u);
		if (auto tid = g_rt.shell->trackIdAt(t->trackIndex)) {
			const auto p = static_cast<uint8_t>(std::clamp<int32_t>(t->pitch, 0, 127));
			(void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOnCmd{tid->value(), p, 100u});
			(void)g_rt.shell->enqueueIsrCommand(platform::AuditionNoteOffCmd{tid->value(), p});
		}
		g_rt.oledDirty = true;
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
		if (g_rt.shiftHeld) {
			setPopup(g_rt.shell->undoLiveEdit() ? "UNDO OK" : "NO UNDO");
			return;
		}
		if (g_rt.ui.menu().isOpen()) g_rt.ui.menu().pressBack();
		else if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			g_rt.selectedSongIdx = (g_rt.selectedSongIdx + g_rt.songFiles.size() - 1u) % g_rt.songFiles.size();
		} else g_rt.browserOpen = false;
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnSelectEnc) {
		if (g_rt.browserOpen) loadSongByIndex(g_rt.selectedSongIdx);
		else { g_rt.ui.menu().pressSelect(); g_rt.oledDirty = true; }
		return;
	}
	if (code == kBtnSong) {
		g_rt.ui.cycleViewMode();
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnKeyboard) {
		g_rt.ui.setViewMode(g_rt.ui.viewMode() == ui::OfficialViewMode::KeyboardView
			? ui::OfficialViewMode::SongView : ui::OfficialViewMode::KeyboardView);
		g_rt.oledDirty = true;
		return;
	}
	if (code == kBtnAffectEntire) {
		g_rt.ui.cycleGoldBank();
		setPopup("KNOB BANK");
		return;
	}
	if (code == kBtnSave) {
		auto saved = g_rt.shell->saveSongSandboxed(g_rt.activeSongPath, g_rt.storage);
		setPopup(saved ? "SAVED SANDBOX" : "SAVE ERR");
		return;
	}
	if (code == kBtnRecord && !g_rt.shiftHeld) {
		if (!g_rt.shell->resampleArmed()) {
			(void)g_rt.shell->enqueueIsrCommand(platform::SetResampleArmCmd{true});
			setPopup("RESAMPLE ARM");
		} else {
			(void)g_rt.shell->enqueueIsrCommand(platform::SetResampleArmCmd{false});
			auto saved = g_rt.shell->flushResampleWav("REC.WAV", g_rt.storage);
			setPopup(saved ? "WAV SAVED" : "REC STOP");
		}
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
		if (g_rt.ui.menu().isOpen()) {
			if (auto changed = g_rt.ui.menu().turnSelect(d.select, g_rt.menuParams)) {
				applyMenuItemToShell(*changed);
			}
		} else if (g_rt.browserOpen && !g_rt.songFiles.empty()) {
			const int n = static_cast<int>(g_rt.songFiles.size());
			g_rt.selectedSongIdx = static_cast<std::size_t>((static_cast<int>(g_rt.selectedSongIdx) + (d.select % n) + n) % n);
		} else if (g_rt.shell->hydratedTrackCount() > 0u) {
			const int n = static_cast<int>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u));
			g_rt.selectedTrackIdx = static_cast<uint8_t>((static_cast<int>(g_rt.selectedTrackIdx) + (d.select % n) + n) % n);
		}
		g_rt.oledDirty = true;
	}
	if (d.scrollY != 0 && g_rt.shell->hydratedTrackCount() > 0u) {
		g_rt.ui.scrollY(d.scrollY);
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

void drainExternalMidiCvOutputs() noexcept {
	platform::ExternalOutputEvent extEv{};
	for (int i = 0; i < 16 && g_rt.shell->popExternalOutput(extEv); ++i) {
		if (extEv.kind == platform::ExternalOutputEvent::Kind::MidiNoteOn) {
			deluge::firmware::rza1::sendDinMidiChannelMsg(
				static_cast<uint8_t>(0x90u | ((extEv.channel - 1u) & 0x0Fu)), extEv.pitch, extEv.velocity);
		} else if (extEv.kind == platform::ExternalOutputEvent::Kind::MidiNoteOff) {
			deluge::firmware::rza1::sendDinMidiChannelMsg(
				static_cast<uint8_t>(0x80u | ((extEv.channel - 1u) & 0x0Fu)), extEv.pitch, 0u);
		} else if (extEv.kind == platform::ExternalOutputEvent::Kind::CvGateOn) {
			const uint8_t ch = static_cast<uint8_t>((extEv.channel - 1u) & 1u);
			const uint16_t dacCode = g_rt.cvCal.midiPitchToDacCode(ch, extEv.pitch);
			deluge::firmware::rza1::sendPhysicalCvVoltageCode(ch, dacCode);
			deluge::firmware::rza1::setPhysicalGateOutput(ch, true, g_rt.cvCal.isGateSTrig(ch));
		} else if (extEv.kind == platform::ExternalOutputEvent::Kind::CvGateOff) {
			const uint8_t ch = static_cast<uint8_t>((extEv.channel - 1u) & 1u);
			deluge::firmware::rza1::setPhysicalGateOutput(ch, false, g_rt.cvCal.isGateSTrig(ch));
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
		} else if (ev.kind == io::DinMidiEventKind::ControlChange) {
			if (auto act = g_rt.ccLearn.processCc(ev.channel, ev.data1, ev.data2)) {
				if (auto tid = g_rt.shell->trackIdAt(act->trackIndex)) {
					(void)g_rt.shell->enqueueIsrCommand(platform::SetTrackFilterCmd{
						tid->value(), std::clamp(act->normalizedValue, 0.04f, 0.98f), g_rt.shell->trackResonanceNormalized(act->trackIndex)});
				}
			}
		} else if (ev.kind == io::DinMidiEventKind::ClockPulse || ev.kind == io::DinMidiEventKind::Start ||
		           ev.kind == io::DinMidiEventKind::Continue || ev.kind == io::DinMidiEventKind::Stop) {
			const auto cf = g_rt.clockFollower.onRealtimeEvent(ev, g_rt.shell->sampleCursor().value(), 44100u);
			if (cf.updatedBpm) (void)g_rt.shell->enqueueIsrCommand(platform::SetTempoBpmCmd{*cf.updatedBpm});
			if (cf.startTransport || ev.kind == io::DinMidiEventKind::Start || ev.kind == io::DinMidiEventKind::Continue) {
				(void)g_rt.shell->enqueueIsrCommand(platform::StartTransportCmd{});
				g_rt.oledDirty = true;
			} else if (cf.stopTransport || ev.kind == io::DinMidiEventKind::Stop) {
				(void)g_rt.shell->enqueueIsrCommand(platform::StopTransportCmd{});
				g_rt.oledDirty = true;
			}
		}
	}

	const bool playing = g_rt.shell->transportPlaying();
	if (playing && !g_rt.lastTransportPlaying) {
		deluge::firmware::rza1::sendDinMidiRealtimeByte(0xFAu);
		deluge::firmware::rza1::setPhysicalGateOutput(2u, true);
		g_rt.lastMidiClockTick = g_rt.shell->transportTick().value();
	} else if (!playing && g_rt.lastTransportPlaying) {
		deluge::firmware::rza1::sendDinMidiRealtimeByte(0xFCu);
		deluge::firmware::rza1::setPhysicalGateOutput(2u, false);
		deluge::firmware::rza1::setPhysicalGateOutput(3u, false);
	}
	g_rt.lastTransportPlaying = playing;
	if (playing) {
		const uint64_t nowTick = g_rt.shell->transportTick().value();
		for (uint8_t pulses = 0u; g_rt.lastMidiClockTick < nowTick && pulses < 4u; ++pulses) {
			++g_rt.lastMidiClockTick;
			deluge::firmware::rza1::sendDinMidiRealtimeByte(0xF8u);
			deluge::firmware::rza1::setPhysicalGateOutput(3u, (g_rt.lastMidiClockTick & 1u) == 0u);
		}
	}
	drainExternalMidiCvOutputs();
}

void pollPicAndOledHandshake() {
	deluge::firmware::rza1::oledSpiController().pollRoutine();
	uint8_t value = 0u;
	for (int i = 0; i < 16 && deluge::firmware::rza1::uartDma().popRxByte(deluge::firmware::rza1::UartPort::Pic, value); ++i) {
		if (deluge::firmware::rza1::oledSpiController().handlePicAckByte(value)) {
			continue;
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
	deluge::firmware::rza1::uartDma().flushTxIfIdle(deluge::firmware::rza1::UartPort::Pic);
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

void renderOledFrameAndEnqueue() {
	if (g_rt.ui.menu().isOpen()) {
		g_rt.ui.menu().render(g_rt.oledFb, g_rt.menuParams);
	} else if (g_rt.browserOpen) {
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
	if (deluge::firmware::rza1::oledSpiController().submitFrame(dst.data(), dst.size())) {
		g_rt.oledBufIndex ^= 1u;
	}
}

void refreshOledAndPadFrame() {
	const uint16_t now = *TCNT[TIMER_SYSTEM_SLOW];
	const bool periodicDue = static_cast<uint16_t>(now - g_rt.lastUiRefreshTick) >= msToSlowTimerCount(120u);
	if (!g_rt.oledDirty && !periodicDue) return;

	if (deluge::firmware::rza1::oledSpiController().isIdle()) {
		g_rt.lastUiRefreshTick = now;
		g_rt.oledDirty = false;
		renderOledFrameAndEnqueue();
	} else {
		g_rt.oledDirty = true;
		return;
	}

	ui::MultiViewGridContext gridCtx{};
	gridCtx.view = g_rt.ui.viewMode();
	gridCtx.trackCount = g_rt.shell ? static_cast<uint8_t>(std::min<std::size_t>(g_rt.shell->hydratedTrackCount(), 8u)) : 0u;
	gridCtx.selectedTrack = g_rt.selectedTrackIdx;
	gridCtx.activeSection = g_rt.shell && g_rt.shell->activeSection()
		? static_cast<uint8_t>(g_rt.shell->activeSection()->value()) : 0u;
	gridCtx.playheadCol = g_rt.shell ? static_cast<uint8_t>((g_rt.shell->transportTick().value() / 6u) & 15u) : 0u;
	gridCtx.playing = g_rt.shell && g_rt.shell->transportPlaying();
	gridCtx.browserOpen = g_rt.browserOpen;
	gridCtx.yScrollRows = g_rt.ui.yScrollRows();
	gridCtx.scale = g_rt.ui.scale();
	for (std::size_t y = 0; y < gridCtx.trackCount; ++y) {
		gridCtx.trackMuted[y] = g_rt.shell->isTrackMuted(y);
		gridCtx.trackIsKit[y] = (g_rt.shell->hydratedEngineKind(y) == platform::HydratedEngineKind::SampleKit);
		gridCtx.activeStepMask[y] = g_rt.shell->trackStepMask16(y);
	}
	ui::DelugeUiController::renderPadGridForView(g_rt.padGrid, gridCtx);

	const bool playing = g_rt.shell && g_rt.shell->transportPlaying();
	deluge::firmware::rza1::uartDma().enqueueTxByte(
		deluge::firmware::rza1::UartPort::Pic, static_cast<uint8_t>((playing ? kPicSetLedOn : kPicSetLedOff) + kLedPlay));
	deluge::firmware::rza1::uartDma().enqueueTxByte(
		deluge::firmware::rza1::UartPort::Pic, static_cast<uint8_t>((g_rt.browserOpen ? kPicSetLedOn : kPicSetLedOff) + kLedLoad));
	deluge::firmware::rza1::uartDma().flushTxIfIdle(deluge::firmware::rza1::UartPort::Pic);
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
