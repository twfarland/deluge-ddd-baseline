/*
 * Copyright © 2014 Renesas Electronics Corporation. All rights reserved.
 * Copyright © 2021-2023 Synthstrom Audible Limited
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

#include "RZA1/system/r_typedefs.h"
#include <stdint.h>
#include <string.h>
#include "RZA1/bsc/bsc_userdef.h"
#include "RZA1/cache/cache.h"
#include "RZA1/compiler/asm/inc/asm.h"
#include "RZA1/cpu_specific.h"
#include "RZA1/gpio/gpio.h"
#include "RZA1/intc/devdrv_intc.h"
#include "RZA1/stb/stb.h"

extern void __libc_init_array(void);
extern int main(void);

#define PLACEMENT_SDRAM_START (0x0C000000u)

extern uint32_t __heap_start;
extern uint32_t __frunk_bss_start;
extern uint32_t __frunk_bss_end;
extern uint32_t __sdram_bss_start;
extern uint32_t __sdram_bss_end;
extern uint32_t __sdram_text_start;
extern uint32_t __sdram_text_end;
extern uint32_t __sdram_data_start;
extern uint32_t __sdram_data_end;
extern uint32_t __sdram_rodata_start;
extern uint32_t __sdram_rodata_end;

void* __dso_handle = NULL;

void _init(void) {}
void _fini(void) {}

static void zeroRange(uint32_t* start, uint32_t* end) {
	for (uint32_t* dst = start; dst < end; ++dst) {
		*dst = 0u;
	}
}

static void relocateSdramSection(uint32_t* start, uint32_t* end) {
	uint32_t* src = (uint32_t*)((uint32_t)&__heap_start + ((uint32_t)start - PLACEMENT_SDRAM_START));
	for (uint32_t* dst = start; dst < end; ++dst, ++src) {
		*dst = *src;
		*src = 0u;
	}
}

static void configureSdramPinMux(void) {
	for (uint8_t pin = 0; pin <= 14; ++pin) {
		setPinMux(3, pin, 1);
	}
	for (uint8_t pin = 0; pin <= 15; ++pin) {
		setPinMux(5, pin, 1);
	}
	for (uint8_t pin = 0; pin <= 6; ++pin) {
		setPinMux(2, pin, 1);
	}
}

void resetprg(void) {
	zeroRange(&__frunk_bss_start, &__frunk_bss_end);
	STB_Init();
	configureSdramPinMux();

	R_INTC_Init();
	R_CACHE_L1Init();
	L2CacheInit();

	__enable_irq();
	__enable_fiq();

	userdef_bsc_cs2_init(0); /* 64 MiB SDRAM at 0x0C000000 */
	memset((void*)EXTERNAL_MEMORY_BEGIN, 0, EXTERNAL_MEMORY_END - EXTERNAL_MEMORY_BEGIN);

	relocateSdramSection(&__sdram_text_start, &__sdram_text_end);
	relocateSdramSection(&__sdram_data_start, &__sdram_data_end);
	relocateSdramSection(&__sdram_rodata_start, &__sdram_rodata_end);
	zeroRange(&__sdram_bss_start, &__sdram_bss_end);

	__libc_init_array();
	main();

	for (;;) {
		__asm__ volatile("wfi");
	}
}
