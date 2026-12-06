/*
 * Copyright © 2020-2026 Synthstrom Audible Limited & Deluge DDD Fork Contributors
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
 *
 * Derived from linker_script_rz_a1l.ld for the standalone DDD core-first RZ/A1L OLED target.
 * Preserves the exact Deluge Shift-boot bootloader header layout (start, code_start, code_end,
 * code_execute, ".BootLoad_ValidProgramTest.") while allowing libstdc++/libc/libm/libgcc to link
 * with --gc-sections and placing the dynamic heap in 64 MiB SDRAM.
 */

OUTPUT_FORMAT("elf32-littlearm", "elf32-bigarm", "elf32-littlearm")
OUTPUT_ARCH(arm)

ENTRY(start)

MEMORY
{
	SDRAM   (rwx) : ORIGIN = 0x0C000000, LENGTH = 0x04000000 /* 64 MiB external SDRAM */
	RAM012L (rwx) : ORIGIN = 0x20000000, LENGTH = 0x00300000 /* 3 MiB on-chip SRAM */
	ROM     (rw)  : ORIGIN = 0x18000000, LENGTH = 0x02000000 /* SPI flash */
}

PROGRAM_STACK_SIZE = 0x8000; /* 32 KiB SYS mode stack */
IRQ_STACK_SIZE     = 0x2000;
FIQ_STACK_SIZE     = 0x2000;
SVC_STACK_SIZE     = 0x2000;
ABT_STACK_SIZE     = 0x2000;
TTB_SIZE           = 0x8000; /* 32 KiB L1 MMU translation table */

INTERNAL_RAM_START = 0x20020000;
INTERNAL_RAM_END   = 0x20300000;

SECTIONS
{
	.frunk_bss (NOLOAD) :
	{
		. = ALIGN(4);
		PROVIDE(__frunk_bss_start = .);
		*(.frunk_bss .frunk_bss*)
		. = ALIGN(4);
		KEEP(*(.frunk_bss))
		PROVIDE(__frunk_bss_end = .);
	} > RAM012L

	/* L1 translation table must be aligned to 16 KiB boundary */
	.ttb_mmu1 INTERNAL_RAM_START (NOLOAD) : ALIGN(0x4000)
	{
		PROVIDE(__frunk_slack_end = .);
		ttb_mmu1_base = .;
		. += TTB_SIZE;
		. = ALIGN(4);
		ttb_mmu1_end = .;
	} > RAM012L

	.irq_stack (NOLOAD) :
	{
		irq_stack_start = .;
		. += IRQ_STACK_SIZE;
		. = ALIGN(4);
		irq_stack_end = .;
		fiq_stack_start = .;
		. += FIQ_STACK_SIZE;
		. = ALIGN(4);
		fiq_stack_end = .;
		svc_stack_start = .;
		. += SVC_STACK_SIZE;
		. = ALIGN(4);
		svc_stack_end = .;
		abt_stack_start = .;
		. += ABT_STACK_SIZE;
		. = ALIGN(4);
		abt_stack_end = .;
	} > RAM012L

	.bss (NOLOAD) :
	{
		_bss = .;
		PROVIDE(__bss_start__ = .);
		*(.bss)
		*(.bss.*)
		*(COMMON)
		. = ALIGN(4);
		PROVIDE(__bss_end__ = .);
		_ebss = .;
	} > RAM012L

	/* First PROGBITS section -> byte 0 of generated .bin image */
	.reset : ALIGN(0x20)
	{
		PROVIDE(program_code_start = .);
		execute = .;
		KEEP(*start.S.o* (.text))
		KEEP(*start.S.o* (.rodata))
		KEEP(*start.S.o* (.data))

		*access.S.o* (.text .rodata .data)
		*initsct.S.o* (.text .rodata .data)
		*reset_handler.S.o* (.text .rodata .data)
		*ttb_init.S.o* (.text .rodata .data)
		address_end_reset = .;
	} > RAM012L

	.text : ALIGN(4)
	{
		_stext = .;
		*(.text)
		*(.text.*)
		*(.text.startup)
		*(.glue_7)
		*(.glue_7t)
		_etext = .;
		PROVIDE(program_code_end = .);
	} > RAM012L

	.rodata : ALIGN(4)
	{
		*(.rodata)
		*(.rodata.*)
		KEEP(*(.init))
		KEEP(*(.fini))
		. = ALIGN(4);
	} > RAM012L

	.ARM.extab : ALIGN(4)
	{
		*(.ARM.extab* .gnu.linkonce.armextab.*)
	} > RAM012L

	.ARM.exidx : ALIGN(4)
	{
		PROVIDE_HIDDEN(__exidx_start = .);
		*(.ARM.exidx* .gnu.linkonce.armexidx.*)
		PROVIDE_HIDDEN(__exidx_end = .);
	} > RAM012L

	.data : ALIGN(8)
	{
		address_start_data_ROM = .;
		_data = .;
		_sdata = .;
		*(.data)
		*(.data.*)
		*(.igot.plt)
		*(.got.plt)
		*(.got)
		. = ALIGN(8);
		address_end_data_ROM = .;
		_edata = .;
	} > RAM012L

	.preinit_array : ALIGN(4)
	{
		PROVIDE_HIDDEN(__preinit_array_start = .);
		KEEP(*(.preinit_array*))
		PROVIDE_HIDDEN(__preinit_array_end = .);
	} > RAM012L

	.init_array : ALIGN(4)
	{
		PROVIDE_HIDDEN(__init_array_start = .);
		KEEP(*(SORT(.init_array.*)))
		KEEP(*(.init_array*))
		PROVIDE_HIDDEN(__init_array_end = .);
	} > RAM012L

	.fini_array : ALIGN(4)
	{
		PROVIDE_HIDDEN(__fini_array_start = .);
		KEEP(*(.fini_array*))
		KEEP(*(SORT(.fini_array.*)))
		PROVIDE_HIDDEN(__fini_array_end = .);
	} > RAM012L

	.tors : ALIGN(4)
	{
		__CTOR_LIST__ = .;
		__ctors = .;
		*(.ctors)
		__ctors_end = .;
		__CTOR_END__ = .;
		__DTOR_LIST__ = .;
		___dtors = .;
		*(.dtors)
		___dtors_end = .;
		__DTOR_END__ = .;
		. = ALIGN(4);
		_mdata = .;
	} > RAM012L

	.heap (NOLOAD) : ALIGN(4)
	{
		PROVIDE(__heap_start__ = .);
		PROVIDE(__heap_start = .);
		PROVIDE(_nl_heap_start = .);
		KEEP(*(.heap))
		. = ALIGN(4);
		PROVIDE(__heap_end__ = .);
		PROVIDE(__heap_end = .);
		PROVIDE(_nl_heap_end = .);
	} > RAM012L

	.sdram_text : AT(ADDR(.heap))
	{
		. = ALIGN(4);
		PROVIDE(__sdram_text_start = .);
		*(.sdram_text .sdram_text*)
		. = ALIGN(4);
		PROVIDE(__sdram_text_end = .);
	} > SDRAM

	.sdram_data : AT(ADDR(.heap) + SIZEOF(.sdram_text))
	{
		. = ALIGN(4);
		PROVIDE(__sdram_data_start = .);
		*(.sdram_data .sdram_data*)
		. = ALIGN(4);
		PROVIDE(__sdram_data_end = .);
	} > SDRAM

	.sdram_rodata : AT(ADDR(.heap) + SIZEOF(.sdram_text) + SIZEOF(.sdram_data))
	{
		. = ALIGN(4);
		PROVIDE(__sdram_rodata_start = .);
		*(.sdram_rodata .sdram_rodata*)
		. = ALIGN(4);
		PROVIDE(__sdram_rodata_end = .);
	} > SDRAM

	/* Reset location counter back to RAM012L right after relocated SDRAM payloads */
	. = ADDR(.heap) + SIZEOF(.sdram_text) + SIZEOF(.sdram_data) + SIZEOF(.sdram_rodata);
	. = ALIGN(0x10000);

	/* Bootloader reads code_end = end from start.S and copies [start .. end) into SRAM */
	end = .;
	_end = .;

	/* Everything below end is NOLOAD and NOT copied from flash/SD by the bootloader */
	.sdram_bss (NOLOAD) : ALIGN(32)
	{
		PROVIDE(__sdram_bss_start = .);
		*(.sdram_bss .sdram_bss*)
		. = ALIGN(32);
		PROVIDE(__sdram_bss_end = .);
	} > SDRAM

	.ddd_sdram_heap (NOLOAD) : ALIGN(0x10000)
	{
		PROVIDE(__ddd_heap_start__ = .);
		. = ORIGIN(SDRAM) + LENGTH(SDRAM) - 0x00100000;
		PROVIDE(__ddd_heap_end__ = .);
	} > SDRAM

	.program_stack (INTERNAL_RAM_END - PROGRAM_STACK_SIZE) (NOLOAD) :
	{
		program_stack_start = .;
		. += PROGRAM_STACK_SIZE;
		. = ALIGN(4);
		program_stack_end = .;
	} > RAM012L

	ASSERT(end <= program_stack_start, "SRAM image overflows into program_stack")
}
