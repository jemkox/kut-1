/*
 * crt0.S — RISC-V startup for w1_soc Gen 3 pokeemerald port.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a spec;
 * reviewed.
 * SPDX-License-Identifier: Apache-2.0
 */

.option push
.option norelax
.section .text._start
.globl _start
.type _start, @function
_start:
    la sp, __stack
    la gp, __global_pointer$
.option pop

    /* Clear .bss. */
    la t0, __bss_start
    la t1, __bss_end
    li t2, 0
.Lclear_bss:
    bgeu t0, t1, .Lclear_bss_done
    sw t2, 0(t0)
    addi t0, t0, 4
    j .Lclear_bss
.Lclear_bss_done:

    /* Zero EWRAM: 256 KiB at 0x81100000. */
    li t0, 0x81100000
    li t1, 0x40000
    add t1, t0, t1
    li t2, 0
.Lzero_ewram:
    bgeu t0, t1, .Lzero_ewram_done
    sw t2, 0(t0)
    addi t0, t0, 4
    j .Lzero_ewram
.Lzero_ewram_done:

    /* Zero IWRAM: 32 KiB at 0x81140000. */
    li t0, 0x81140000
    li t1, 0x8000
    add t1, t0, t1
    li t2, 0
.Lzero_iwram:
    bgeu t0, t1, .Lzero_iwram_done
    sw t2, 0(t0)
    addi t0, t0, 4
    j .Lzero_iwram
.Lzero_iwram_done:

    /* Zero PORT_IO: 1 KiB at 0x81148000. */
    li t0, 0x81148000
    li t1, 0x400
    add t1, t0, t1
    li t2, 0
.Lzero_io:
    bgeu t0, t1, .Lzero_io_done
    sw t2, 0(t0)
    addi t0, t0, 4
    j .Lzero_io
.Lzero_io_done:

    call __libc_init_array

    la t0, trap_entry
    csrw mtvec, t0

    call main

    /* Halt the simulation. */
    li t0, 1
    csrw 0x3ff, t0
.Lhalt:
    j .Lhalt
.size _start, .-_start

    .align 2
.globl trap_entry
.type trap_entry, @function
trap_entry:
    addi sp, sp, -128

    /* Frame layout:
     * 0   unused
     * 4   x1
     * 8   x2 (old sp)
     * 12  x3
     * ...
     * 124 x31
     */

    sw x1, 4(sp)
    sw x5, 20(sp)
    sw x10, 40(sp)

    addi t0, sp, 128
    sw t0, 8(sp)

    sw x3, 12(sp)
    sw x4, 16(sp)
    /* x5 already saved. */
    sw x6, 24(sp)
    sw x7, 28(sp)
    sw x8, 32(sp)
    sw x9, 36(sp)
    /* x10 already saved. */
    sw x11, 44(sp)
    sw x12, 48(sp)
    sw x13, 52(sp)
    sw x14, 56(sp)
    sw x15, 60(sp)
    sw x16, 64(sp)
    sw x17, 68(sp)
    sw x18, 72(sp)
    sw x19, 76(sp)
    sw x20, 80(sp)
    sw x21, 84(sp)
    sw x22, 88(sp)
    sw x23, 92(sp)
    sw x24, 96(sp)
    sw x25, 100(sp)
    sw x26, 104(sp)
    sw x27, 108(sp)
    sw x28, 112(sp)
    sw x29, 116(sp)
    sw x30, 120(sp)
    sw x31, 124(sp)

    addi a0, sp, 0
    call port_trap

    lw x1, 4(sp)
    lw x3, 12(sp)
    lw x4, 16(sp)
    lw x5, 20(sp)
    lw x6, 24(sp)
    lw x7, 28(sp)
    lw x8, 32(sp)
    lw x9, 36(sp)
    lw x10, 40(sp)
    lw x11, 44(sp)
    lw x12, 48(sp)
    lw x13, 52(sp)
    lw x14, 56(sp)
    lw x15, 60(sp)
    lw x16, 64(sp)
    lw x17, 68(sp)
    lw x18, 72(sp)
    lw x19, 76(sp)
    lw x20, 80(sp)
    lw x21, 84(sp)
    lw x22, 88(sp)
    lw x23, 92(sp)
    lw x24, 96(sp)
    lw x25, 100(sp)
    lw x26, 104(sp)
    lw x27, 108(sp)
    lw x28, 112(sp)
    lw x29, 116(sp)
    lw x30, 120(sp)
    lw x31, 124(sp)

    /* Restore sp from the saved old sp. */
    lw x2, 8(sp)

    mret
.size trap_entry, .-trap_entry

.section .text
