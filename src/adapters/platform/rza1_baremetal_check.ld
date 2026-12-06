/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Bare-metal RZ/A1L memory-budget link verification script (T043).
 * Matches RZ/A1L physical regions from linker_script_rz_a1l.ld:
 *   On-chip SRAM: 0x20000000, length 3 MiB (0x00300000)
 *   External SDRAM: 0x0C000000, length 64 MiB (0x04000000)
 */
ENTRY(_start)

MEMORY {
    SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 3M
    SDRAM (rwx) : ORIGIN = 0x0C000000, LENGTH = 64M
}

SECTIONS {
    .text : {
        *(.text.startup*)
        *(.text*)
        *(.rodata*)
        *(.glue_7) *(.glue_7t)
        *(.eh_frame*)
    } > SRAM

    .ARM.extab : { *(.ARM.extab*) } > SRAM
    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > SRAM

    .init_array : {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } > SRAM

    .fini_array : {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } > SRAM

    .data : {
        __data_start__ = .;
        *(.data*)
        __data_end__ = .;
    } > SRAM

    .bss (NOLOAD) : {
        __bss_start__ = .;
        *(.bss*)
        *(COMMON)
        __bss_end__ = .;
    } > SRAM

    .heap (NOLOAD) : {
        . = ALIGN(8);
        end = .;
        _end = .;
        __end__ = .;
        . = . + 16M;
        __HeapLimit = .;
    } > SDRAM

    .stack (NOLOAD) : {
        . = ALIGN(8);
        . = . + 32K;
        __stack = .;
        _stack = .;
    } > SRAM
}
