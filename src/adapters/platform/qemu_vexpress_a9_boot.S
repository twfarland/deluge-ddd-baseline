/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Minimal bare-metal Cortex-A9 startup for QEMU vexpress-a9 (VFPv3/NEON enable + C++ init). */
.syntax unified
.cpu cortex-a9
.fpu neon
.arm

.section .text.boot, "ax"
.global _start
.extern __bss_start__
.extern __bss_end__
.extern __stack_top__
.extern __libc_init_array
.extern main

_start:
    /* 1. Enable CP10 & CP11 (VFPv3 / NEON) full access in CPACR before any hard-float C++ runs. */
    mrc p15, 0, r0, c1, c0, 2
    orr r0, r0, #(0xF << 20)
    mcr p15, 0, r0, c1, c0, 2
    isb
    mov r0, #0x40000000
    vmsr fpexc, r0

    /* 2. Initialize stack pointer (8-byte aligned per AAPCS). */
    ldr sp, =__stack_top__
    bic sp, sp, #7

    /* 3. Zero .bss section. */
    ldr r0, =__bss_start__
    ldr r1, =__bss_end__
    mov r2, #0
1:
    cmp r0, r1
    bhs 2f
    str r2, [r0], #4
    b 1b
2:
    /* 4. Run C++ static constructors and jump to main(). */
    bl __libc_init_array
    bl main

    /* 5. Exit QEMU cleanly via ARM semihosting SYS_EXIT (0x18). */
    /* r0 == 0 -> ADP_Stopped_ApplicationExit (0x20026); else error exit (1). */
    cmp r0, #0
    ldreq r1, =0x20026
    movne r1, #1
    mov r0, #0x18
    svc #0x123456
3:
    b 3b
