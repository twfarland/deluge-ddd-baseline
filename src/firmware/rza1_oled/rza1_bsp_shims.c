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

#include "RZA1/cpu_specific.h"
#include "RZA1/intc/devdrv_intc.h"
#include "RZA1/mtu/mtu.h"
#include "definitions.h"
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

extern void deluge_ddd_audio_pump(void);
extern void deluge_ddd_on_sd_ejected(void);

extern uint8_t __ddd_heap_start__[];
extern uint8_t __ddd_heap_end__[];

static uint8_t* g_heap_cursor = NULL;
static volatile bool g_sd_routine_lock = false;

int pendingGlobalMIDICommandNumClustersWritten = 0;

/* Newlib syscall shims backed by 64 MiB SDRAM heap */
caddr_t _sbrk(int incr) {
	if (g_heap_cursor == NULL) {
		g_heap_cursor = __ddd_heap_start__;
	}
	uint8_t* prev = g_heap_cursor;
	intptr_t next_addr = (intptr_t)prev + incr;
	if (next_addr < (intptr_t)__ddd_heap_start__ || next_addr > (intptr_t)__ddd_heap_end__) {
		errno = ENOMEM;
		return (caddr_t)-1;
	}
	g_heap_cursor = (uint8_t*)next_addr;
	return (caddr_t)prev;
}

int _write(int fd, const char* ptr, int len) {
	(void)fd;
	(void)ptr;
	return len;
}

int _read(int fd, char* ptr, int len) {
	(void)fd;
	(void)ptr;
	(void)len;
	return 0;
}

int _close(int fd) {
	(void)fd;
	return -1;
}

int _lseek(int fd, int ptr, int dir) {
	(void)fd;
	(void)ptr;
	(void)dir;
	return 0;
}

int _fstat(int fd, struct stat* st) {
	(void)fd;
	st->st_mode = S_IFCHR;
	return 0;
}

int _isatty(int fd) {
	(void)fd;
	return 1;
}

int _kill(int pid, int sig) {
	(void)pid;
	(void)sig;
	errno = EINVAL;
	return -1;
}

int _getpid(void) {
	return 1;
}

void _exit(int status) {
	(void)status;
	for (;;) {
		__asm__ volatile("wfi");
	}
}

/* Timer unit conversions matching RZ/A1L MTU2 prescalers in main() */
uint32_t msToSlowTimerCount(uint32_t ms) {
	return (uint32_t)(((uint64_t)ms * 33u) + ((uint64_t)ms / 2u));
}

uint32_t usToFastTimerCount(uint32_t us) {
	return (uint32_t)(((uint64_t)us * 528u) / 1000u);
}

uint32_t fastTimerCountToUS(uint32_t timerCount) {
	return (uint32_t)(((uint64_t)timerCount * 1000u) / 528u);
}

uint32_t superfastTimerCountToUS(uint32_t timerCount) {
	return (uint32_t)(((uint64_t)timerCount * 1000u) / 33792u);
}

uint32_t superfastTimerCountToNS(uint32_t timerCount) {
	return (uint32_t)(((uint64_t)timerCount * 1000000u) / 33792u);
}

void delayMS(uint32_t ms) {
	uint16_t start = *TCNT[TIMER_SYSTEM_SLOW];
	uint32_t waitTicks = msToSlowTimerCount(ms);
	while ((uint16_t)(*TCNT[TIMER_SYSTEM_SLOW] - start) < waitTicks) {
		__asm__ volatile("nop");
	}
}

void delayUS(uint32_t us) {
	uint16_t start = *TCNT[TIMER_SYSTEM_FAST];
	uint32_t waitTicks = usToFastTimerCount(us);
	if (waitTicks == 0u) {
		waitTicks = 1u;
	}
	while ((uint16_t)(*TCNT[TIMER_SYSTEM_FAST] - start) < waitTicks) {
		__asm__ volatile("nop");
	}
}

/* Minimal RZ/A1L BSP callbacks (zero legacy deluge.cpp or AudioEngine linkage) */
void logAudioAction(char const* action) {
	(void)action;
}

void fault_handler_print_freeze_pointers(uint32_t lr, uint32_t sp) {
	(void)lr;
	(void)sp;
}

void freezeWithError(char const* errmsg) {
	(void)errmsg;
	__asm__ volatile("cpsid if" ::: "memory");
	for (;;) {
		__asm__ volatile("wfi");
	}
}

void handle_cpu_fault(uint32_t exception_lr, cpu_fault_type exception_type, uint32_t sys_lr, uint32_t sys_sp) {
	(void)exception_lr;
	(void)exception_type;
	(void)sys_lr;
	(void)sys_sp;
	freezeWithError("CPUF");
}

void routineForSD(void) {
	if (intc_func_active != 0u || g_sd_routine_lock) {
		return;
	}
	g_sd_routine_lock = true;
	deluge_ddd_audio_pump();
	g_sd_routine_lock = false;
}

void routineWithClusterLoading(void) {
	routineForSD();
}

void loadAnyEnqueuedClustersRoutine(void) {
	routineForSD();
}

void midiAndGateTimerGoneOff(void) {}
void cvSent(void) {}
void sdCardInserted(void) {}

void sdCardEjected(void) {
	deluge_ddd_on_sd_ejected();
}

void setNumeric(char* text) {
	(void)text;
}

void setNumericNumber(int32_t number) {
	(void)number;
}

void uartPrint(char const* output) {
	(void)output;
}

void uartPrintln(char const* output) {
	(void)output;
}

void uartPrintNumber(int32_t number) {
	(void)number;
}
