/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bare-metal Cortex-A9 linker script for QEMU -M vexpress-a9 (DRAM at 0x60000000). */
ENTRY(_start)

MEMORY
{
    DRAM (rwx) : ORIGIN = 0x60010000, LENGTH = 64M
}

SECTIONS
{
    .text : {
        KEEP(*(.text.boot))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.eh_frame*)
    } > DRAM

    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > DRAM
    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
        __exidx_end = .;
    } > DRAM

    .init_array : ALIGN(4) {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } > DRAM

    .fini_array : ALIGN(4) {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } > DRAM

    .data : ALIGN(8) {
        *(.data .data.*)
    } > DRAM

    .bss (NOLOAD) : ALIGN(8) {
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(8);
        __bss_end__ = .;
        _end = .;
        end = .;
    } > DRAM

    .heap (NOLOAD) : ALIGN(8) {
        __heap_start__ = .;
        . += 16M;
        __heap_end__ = .;
    } > DRAM

    .stack (NOLOAD) : ALIGN(8) {
        . += 128K;
        __stack_top__ = .;
    } > DRAM
}
