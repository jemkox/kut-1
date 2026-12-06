# soc_selftest.S — Watch 1 SoC bring-up test (boot ROM at 0x0001_0000).
# Prints "W1 SoC" on UART0, runs the checks below, then prints "PASS" (or
# "FAIL <n>") and stops through the test-halt CSR 0x3ff.
#   1 SYSCTL.ID          2 cached RAM through the write buffer
#   3 uncached ordering  4 unmapped address -> bus error -> load access fault
#                          (the v1 core returns all-ones instead; both pass)
#   5 CLINT timer IRQ    6 DISP_DMA from RAM + PLIC IRQ while the CPU works
# Board build (-DBOARD -DUART_DLL=n): UART0 at 115200 baud (n = sys_clk /
# 1 843 200), and step 6 is skipped: the FPGA build has no DISP_DMA.
#ifndef UART_DLL
#define UART_DLL 1
#endif
  .option norvc
  .include "tests/soc/platform.inc"
  .equ UART0,   0x10000000
  .equ DMA,     0x10002000
  .equ SYSCTL,  0x10005000
  .equ CLINT,   0x02000000
  .equ PLIC,    0x0C000000
  .equ RAM,     0x80000000
  .equ FLAGS,   0x80000000          # +0 timer count, +4 DMA count
  .equ BUF,     0x80001000          # RAM test area
  .equ FB,      0x80002000          # 256-byte "framebuffer"

  .section .text
  .globl _start
_start:
  PLATFORM_CHECK                    # the platform ID (platform.inc)
  la    t0, trap
  csrw  mtvec, t0
  # RAM is usable once SYSCTL.STATUS.RAM_READY is set (SDRAM power-up)
  li    t0, SYSCTL
1:lw    t1, 0x0C(t0)
  andi  t1, t1, 2
  beqz  t1, 1b
  li    sp, 0x80010000
  # UART0: divisor UART_DLL (1: fast in simulation), 8N1
  li    s0, UART0
  li    t0, 0x80
  sw    t0, 12(s0)                  # LCR.DLAB
  li    t0, UART_DLL
  sw    t0, 0(s0)                   # DLL
  sw    zero, 4(s0)                 # DLM
  li    t0, 3
  sw    t0, 12(s0)                  # 8N1
  la    a0, msg_hello
  call  puts

  # 1: SYSCTL.ID
  li    a1, 1
  li    t0, SYSCTL
  lw    t1, 0(t0)
  li    t2, 0x57310001
  bne   t1, t2, fail

  # 2: cached RAM: write 64 words, read back
  li    a1, 2
  li    t0, BUF
  li    t1, 0
1:sw    t1, 0(t0)
  addi  t0, t0, 4
  addi  t1, t1, 3
  li    t2, 192
  bne   t1, t2, 1b
  li    t0, BUF
  li    t1, 0
1:lw    t3, 0(t0)
  bne   t3, t1, fail
  addi  t0, t0, 4
  addi  t1, t1, 3
  li    t2, 192
  bne   t1, t2, 1b
  # byte and halfword stores, misaligned word load
  li    t0, BUF
  li    t1, 0xA5
  sb    t1, 1(t0)
  lbu   t3, 1(t0)
  bne   t3, t1, fail
  li    t1, 0x1234
  sh    t1, 6(t0)
  lhu   t3, 6(t0)
  bne   t3, t1, fail

  # 3: uncached write then read (strong ordering)
  li    a1, 3
  li    t0, SYSCTL
  li    t1, 0x13572468
  sw    t1, 0x14(t0)                # SCRATCH
  lw    t3, 0x14(t0)
  bne   t3, t1, fail

  # 4: unmapped address -> ERR -> load access fault (v2) or all-ones (v1)
  li    a1, 4
  li    s1, FLAGS
  sw    zero, 8(s1)
  li    t3, 0
  li    t0, 0x20000000
  lw    t3, 0(t0)
  lw    t1, 8(s1)                   # the handler counted a load access fault
  bnez  t1, 4f
  li    t1, -1
  bne   t3, t1, fail
4:

  # 5: CLINT timer interrupt
  li    a1, 5
  li    s1, FLAGS
  sw    zero, 0(s1)
  sw    zero, 4(s1)
  li    t0, CLINT
  li    t1, 0xBFF8
  add   t1, t0, t1
  lw    t2, 0(t1)                   # mtime low
  addi  t2, t2, 20
  li    t3, 0x4000
  add   t3, t0, t3
  sw    zero, 4(t3)                 # mtimecmp hi = 0 (mtime starts at 0)
  sw    t2, 0(t3)                   # mtimecmp lo = now + 20 us
  li    t0, 0x80
  csrs  mie, t0                     # MTIE
  csrsi mstatus, 8                  # MIE
  li    t4, 200000
1:lw    t0, 0(s1)
  bnez  t0, 2f
  wfi
  addi  t4, t4, -1
  bnez  t4, 1b
  j     fail
2:

#ifndef BOARD
  # 6: DMA 256 bytes from RAM over SPI, completion via PLIC source 3
  li    a1, 6
  li    t0, FB
  li    t1, 0
1:sb    t1, 0(t0)
  addi  t0, t0, 1
  addi  t1, t1, 1
  li    t2, 256
  bne   t1, t2, 1b
  li    t0, PLIC
  li    t1, 1
  sw    t1, 12(t0)                  # priority[3] = 1
  li    t1, 0x2000
  add   t1, t0, t1
  li    t2, 8
  sw    t2, 0(t1)                   # enable source 3
  li    t1, 0x200000
  add   t1, t0, t1
  sw    zero, 0(t1)                 # threshold 0
  li    t0, 0x800
  csrs  mie, t0                     # MEIE
  li    t0, DMA
  sw    zero, 0x10(t0)              # CLKDIV 0: SCLK = clk / 2
  li    t1, FB
  sw    t1, 0x08(t0)                # SRC
  li    t1, 256
  sw    t1, 0x0C(t0)                # LEN
  li    t1, 0x9                     # START | IRQ_EN
  sw    t1, 0x00(t0)
  # keep the CPU busy in RAM while the DMA shares the bus
  li    t0, BUF
  li    t5, 0
  li    t4, 400
1:lw    t1, 0(t0)
  add   t5, t5, t1
  sw    t5, 4(t0)
  addi  t4, t4, -1
  bnez  t4, 1b
  li    t4, 200000
1:lw    t0, 4(s1)
  bnez  t0, 2f
  addi  t4, t4, -1
  bnez  t4, 1b
  j     fail
2:
#endif
  la    a0, msg_pass
  call  puts
  li    t0, 1
  csrw  0x3ff, t0                   # test halt
3:j     3b

fail:
  csrci mstatus, 8
  la    a0, msg_fail
  call  puts
  addi  a0, a1, '0'
  call  putc
  li    a0, '\n'
  call  putc
  li    t0, 1
  csrw  0x3ff, t0
1:j     1b

# ---- trap handler: timer and PLIC; anything else fails ----
  .align 2
trap:
  addi  sp, sp, -16
  sw    t0, 0(sp)
  sw    t1, 4(sp)
  sw    t2, 8(sp)
  csrr  t0, mcause
  li    t1, 0x80000007
  beq   t0, t1, t_timer
  li    t1, 0x8000000B
  beq   t0, t1, t_ext
  li    t1, 5
  beq   t0, t1, t_lfault
  li    a1, 9
  j     fail
t_lfault:                           # load access fault: count it, skip the load
  li    t0, FLAGS
  li    t1, 1
  sw    t1, 8(t0)
  csrr  t0, mepc
  addi  t0, t0, 4
  csrw  mepc, t0
  j     t_out
t_timer:
  li    t0, CLINT
  li    t1, 0x4000
  add   t0, t0, t1
  li    t1, -1
  sw    t1, 4(t0)                   # mtimecmp = max
  sw    t1, 0(t0)
  li    t0, FLAGS
  lw    t1, 0(t0)
  addi  t1, t1, 1
  sw    t1, 0(t0)
  j     t_out
t_ext:
  li    t0, PLIC
  li    t1, 0x200004
  add   t0, t0, t1
  lw    t1, 0(t0)                   # claim
  li    t2, 3
  bne   t1, t2, t_bad
  li    t2, DMA
  li    t1, 2
  sw    t1, 4(t2)                   # STATUS.DONE (W1C)
  li    t1, 3
  sw    t1, 0(t0)                   # complete
  li    t0, FLAGS
  lw    t1, 4(t0)
  addi  t1, t1, 1
  sw    t1, 4(t0)
  j     t_out
t_bad:
  li    a1, 8
  j     fail
t_out:
  lw    t0, 0(sp)
  lw    t1, 4(sp)
  lw    t2, 8(sp)
  addi  sp, sp, 16
  mret

# ---- UART0 output (polls LSR.THRE) ----
putc:
  li    t6, UART0
1:lw    t0, 0x14(t6)
  andi  t0, t0, 0x20
  beqz  t0, 1b
  sw    a0, 0(t6)
  ret
puts:
  mv    t3, ra
  mv    t2, a0
1:lbu   a0, 0(t2)
  beqz  a0, 2f
  call  putc
  addi  t2, t2, 1
  j     1b
2:mv    ra, t3
  ret

  .section .rodata
msg_hello: .asciz "W1 SoC\n"
msg_pass:  .asciz "PASS\n"
msg_fail:  .asciz "FAIL "
