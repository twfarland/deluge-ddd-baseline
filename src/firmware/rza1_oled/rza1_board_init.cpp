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

#include "rza1_board_init.hpp"
#include <algorithm>
#include <span>

extern "C" {
#include "OSLikeStuff/timers_interrupts/timers_interrupts.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
#include "RZA1/mtu/mtu.h"
#include "RZA1/oled/oled_low_level.h"
#include "RZA1/rspi/rspi.h"
#include "RZA1/ssi/ssi.h"
#include "RZA1/system/iodefines/rspi_iodefine.h"
#include "RZA1/uart/sio_char.h"
#include "definitions.h"
#include "deluge/drivers/oled/oled.h"
#include "deluge/drivers/ssi/ssi.h"
#include "deluge/drivers/uart/uart.h"
#include "deluge/util/cfunctions.h"
}

namespace deluge::firmware::rza1 {
namespace {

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

constexpr uint8_t kPicSetDebounce = 18;
constexpr uint8_t kPicSetRefreshTime = 19;
constexpr uint8_t kPicResendButtons = 22;
constexpr uint8_t kPicSetFlashLen = 23;
constexpr uint8_t kPicSetUartSpeed = 225;
constexpr uint8_t kPicSetMinIrqInterval = 244;
constexpr uint8_t kPicEnableOled = 247;
constexpr uint8_t kPicSelectOled = 248;
constexpr uint8_t kPicDeselectOled = 249;
constexpr uint8_t kPicSetDcLow = 250;
constexpr uint32_t kPicPadsBaudHz = 200000u;

int32_t floatToQ31(float sample) noexcept {
	const float clamped = std::clamp(sample, -0.99999f, 0.99999f);
	return static_cast<int32_t>(clamped * 2147483647.0f);
}

void picSendPair(uint8_t cmd, uint8_t arg) noexcept {
	bufferPICUart(cmd);
	bufferPICUart(arg);
}

} // namespace

void initBoardClocksUartAndSdPins() noexcept {
	setPinMux(7, 11, 6);
	setPinMux(6, 9, 3);
	setPinMux(6, 10, 3);
	setPinMux(6, 8, 3);
	setPinMux(6, 11, 3);

	mtuEnableAccess();
	setupRunningClock(TIMER_SYSTEM_SLOW, 1024);
	setupRunningClock(TIMER_SYSTEM_FAST, 64);
	setupRunningClock(TIMER_SYSTEM_SUPERFAST, 1);

	uartInit(UART_ITEM_MIDI, 31250u);
	setPinMux(6, 15, 5);
	setPinMux(6, 14, 5);

	uartInit(UART_ITEM_PIC, UART_INITIAL_SPEED_PIC_PADS_HZ);
	setPinMux(3, 15, 5);
	setPinMux(1, 9, 3);
	initUartDMA();

	for (uint8_t pin = 0; pin <= 7; ++pin) {
		setPinMux(7, pin, 3);
	}
}

void initBoardOledAndAudioHardware() noexcept {
	bufferPICUart(kPicEnableOled);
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
	bufferPICUart(kPicSetDcLow);
	bufferPICUart(kPicEnableOled);
	bufferPICUart(kPicSelectOled);
	uartFlushIfNotSending(UART_ITEM_PIC);
	delayMS(5u);
	oledMainInit();
	bufferPICUart(kPicDeselectOled);
	uartFlushIfNotSending(UART_ITEM_PIC);

	while (uartItems[UART_ITEM_PIC].txSending || uartGetTxBufferFullnessByItem(UART_ITEM_PIC) != 0) {
		__asm__ volatile("nop");
	}
	uartSetBaudRate(UART_CHANNEL_PIC, kPicPadsBaudHz);

	for (int32_t* p = getTxBufferStart(); p < getTxBufferEnd(); ++p) {
		*p = 0;
	}
	ssiInit(0u, 1u);
	setOutputState(kCodecPort, kCodecPin, 1);

	bufferPICUart(kPicResendButtons);
	uartFlushIfNotSending(UART_ITEM_PIC);
}

void updateSpeakerJackRouting() noexcept {
	const bool outL = readInput(kLineOutLPort, kLineOutLPin) != 0u;
	const bool outR = readInput(kLineOutRPort, kLineOutRPin) != 0u;
	const bool hp = readInput(kHeadphonePort, kHeadphonePin) != 0u;
	setOutputState(kSpeakerPort, kSpeakerPin, (!hp && !outL && !outR) ? 1 : 0);
}

void SsiAudioDmaPump::reset() noexcept {
	writePtr_ = getTxBufferStart();
	lastPumpFastTick_ = *TCNT[TIMER_SYSTEM_FAST];
	leadFrames_ = static_cast<std::size_t>(SSI_TX_BUFFER_NUM_SAMPLES);
	maxIsrUs_ = 0u;
	xrunCount_ = 0u;
}

void SsiAudioDmaPump::pump(deluge::adapters::platform::DelugeApplicationShell* shell) noexcept {
	if (shell == nullptr || writePtr_ == nullptr) return;
	int32_t* const txStart = getTxBufferStart();
	int32_t* const txEnd = getTxBufferEnd();
	const uint16_t fastNow = *TCNT[TIMER_SYSTEM_FAST];
	auto* const dmaPlace = static_cast<int32_t*>(getTxBufferCurrentPlace());
	const std::ptrdiff_t bufWords = txEnd - txStart;
	const std::size_t bufFrames = static_cast<std::size_t>(bufWords / 2);

	const uint16_t elapsedFast = static_cast<uint16_t>(fastNow - lastPumpFastTick_);
	const std::size_t elapsedFrames =
	    static_cast<std::size_t>((static_cast<uint64_t>(elapsedFast) * 44100ULL) / 528000ULL);
	const bool timerUnderrun = (elapsedFrames >= leadFrames_);

	std::ptrdiff_t freeWords = dmaPlace - writePtr_;
	if (freeWords < 0) freeWords += bufWords;
	const std::size_t rawFreeFrames = static_cast<std::size_t>(freeWords / 2);

	if (!timerUnderrun && rawFreeFrames < 32u) {
		lastPumpFastTick_ = fastNow;
		leadFrames_ = bufFrames - rawFreeFrames;
		return;
	}
	if (timerUnderrun || rawFreeFrames >= static_cast<std::size_t>(SSI_TX_BUFFER_NUM_SAMPLES - 8)) {
		++xrunCount_;
	}
	const std::size_t framesToRender = timerUnderrun ? 64u : std::min<std::size_t>(rawFreeFrames, 64u);
	if (timerUnderrun) writePtr_ = dmaPlace;

	const uint16_t t0 = *TCNT[TIMER_SYSTEM_SUPERFAST];
	deluge::audio::StereoBufferView view{
		std::span<float>(mixL_.data(), framesToRender),
		std::span<float>(mixR_.data(), framesToRender),
	};
	(void)shell->processAudioIsrBlock(view);
	const uint16_t elapsedTicks = static_cast<uint16_t>(*TCNT[TIMER_SYSTEM_SUPERFAST] - t0);
	const uint32_t elapsedUs = superfastTimerCountToUS(elapsedTicks);
	if (elapsedUs > maxIsrUs_) maxIsrUs_ = elapsedUs;

	int32_t* dst = writePtr_;
	for (std::size_t i = 0; i < framesToRender; ++i) {
		*dst++ = floatToQ31(mixL_[i]);
		*dst++ = floatToQ31(mixR_[i]);
		if (dst >= txEnd) dst = txStart;
	}
	writePtr_ = dst;
	lastPumpFastTick_ = fastNow;
	leadFrames_ = timerUnderrun ? framesToRender : ((bufFrames - rawFreeFrames) + framesToRender);
}

} // namespace deluge::firmware::rza1
