# boot_loader.S — boot ROM for boards: receives a program over UART0 and runs
# it (until the NAND boot of contract §8–§9 exists). Host side:
# tools/w1load.py.
#
# UART0 runs at LOADER_BAUD (default 115200), the divisor worked out from
# SYSCTL.SYS_CLK_HZ, so one ROM works at any sys_clk. The ROM prints
# "W1 loader ready" and waits for a packet, all words little-endian:
#   "W1LD", load address, length, entry, <length bytes>, CRC-32 of the bytes
# (the zlib / IEEE CRC-32). The image must lie in RAM (0x8000_0000 up to
# 0x8800_0000) and start on a word boundary. It answers "OK" and jumps to
# the entry, or "BAD HEADER" / "BAD CRC" and waits for the next packet. No
# stack is used.
#
# The image goes into RAM in whole words (a last partial word padded with
# zeros, so up to 3 bytes past the image are written): byte writes need the
# RAM's byte masks, and the loader should not depend on them (the program it
# loads can test them; bench/soc/sdram_test.c does).
#ifndef LOADER_BAUD
#define LOADER_BAUD 115200
#endif
  .option norvc
  .include "tests/soc/platform.inc"
  .equ UART0,   0x10000000
  .equ SYSCTL,  0x10005000

  .section .text
  .globl _start
_start:
  PLATFORM_CHECK                    # the platform ID (platform.inc)
  # RAM is usable once SYSCTL.STATUS.RAM_READY is set (SDRAM power-up)
  li    t0, SYSCTL
1:lw    t1, 0x0C(t0)
  andi  t1, t1, 2
  beqz  t1, 1b
  # UART0: divisor = round(SYS_CLK_HZ / (16 * LOADER_BAUD)), at least 1, 8N1
  lw    t1, 0x08(t0)
  li    t2, 16 * LOADER_BAUD
  srli  t3, t2, 1
  add   t1, t1, t3
  divu  t1, t1, t2
  bnez  t1, 2f
  li    t1, 1
2:li    s0, UART0
  li    t0, 0x83
  sw    t0, 12(s0)                  # LCR: DLAB, 8N1
  andi  t2, t1, 0xFF
  sw    t2, 0(s0)                   # DLL
  srli  t2, t1, 8
  sw    t2, 4(s0)                   # DLM
  li    t0, 3
  sw    t0, 12(s0)
  li    s8, 0xEDB88320              # CRC-32 polynomial (reflected)

restart:
  la    a0, msg_ready
  jal   ra, puts
  # sync on the magic "W1LD"
  li    s1, 0                       # characters matched
magic:
  jal   ra, getc
  la    t0, msg_magic
  add   t0, t0, s1
  lbu   t1, 0(t0)
  beq   a0, t1, 3f
  li    s1, 0
  li    t1, 'W'
  bne   a0, t1, magic
  li    s1, 1
  j     magic
3:addi  s1, s1, 1
  li    t1, 4
  bne   s1, t1, magic

  jal   s11, getw
  mv    s2, a0                      # load address
  jal   s11, getw
  mv    s3, a0                      # length
  jal   s11, getw
  mv    s4, a0                      # entry
  # the image must lie in RAM: 0x8000_0000 <= addr, addr + len <= 0x8800_0000
  li    t0, 0x80000000
  bltu  s2, t0, bad_header
  andi  t0, s2, 3
  bnez  t0, bad_header              # not on a word boundary
  add   t1, s2, s3
  bltu  t1, s2, bad_header          # wrapped
  li    t0, 0x88000000
  bgtu  t1, t0, bad_header

  li    s5, -1                      # CRC
  mv    s6, s2
  mv    s7, s3
  li    s9, 0                       # the word being gathered
  li    s10, 0                      # its next byte's shift: 0, 8, 16, 24
body:
  beqz  s7, 5f
  jal   ra, getc
  sll   t5, a0, s10
  or    s9, s9, t5
  addi  s10, s10, 8
  li    t5, 32
  bne   s10, t5, 8f
  andi  t5, s6, -4                  # the word this, its fourth byte, completes
  sw    s9, 0(t5)
  li    s9, 0
  li    s10, 0
8:xor   s5, s5, a0
  li    t2, 8
4:andi  t0, s5, 1
  srli  s5, s5, 1
  beqz  t0, 6f
  xor   s5, s5, s8
6:addi  t2, t2, -1
  bnez  t2, 4b
  addi  s6, s6, 1
  addi  s7, s7, -1
  j     body
5:beqz  s10, 9f                     # a last partial word, zero-padded
  addi  t5, s6, -1
  andi  t5, t5, -4
  sw    s9, 0(t5)
9:jal   s11, getw
  not   s5, s5
  bne   a0, s5, bad_crc

  la    a0, msg_ok
  jal   ra, puts
  # let "OK" leave the UART, then run the image from fresh instruction fetches
7:lw    t0, 0x14(s0)
  andi  t0, t0, 0x40                # LSR.TEMT
  beqz  t0, 7b
  fence
  fence.i
  jr    s4

bad_header:
  la    a0, msg_bad_header
  jal   ra, puts
  j     restart
bad_crc:
  la    a0, msg_bad_crc
  jal   ra, puts
  j     restart

# a0 = the next received byte
getc:
1:lw    t0, 0x14(s0)
  andi  t0, t0, 1                   # LSR.DR
  beqz  t0, 1b
  lw    a0, 0(s0)
  andi  a0, a0, 0xFF
  ret

# a0 = the next four bytes, little-endian; returns through s11
getw:
  li    t3, 0
  li    t4, 0
1:
2:lw    t0, 0x14(s0)
  andi  t0, t0, 1
  beqz  t0, 2b
  lw    t1, 0(s0)
  andi  t1, t1, 0xFF
  sll   t1, t1, t4
  or    t3, t3, t1
  addi  t4, t4, 8
  li    t1, 32
  bne   t4, t1, 1b
  mv    a0, t3
  jr    s11

# print the string at a0
puts:
1:lbu   t1, 0(a0)
  beqz  t1, 3f
2:lw    t0, 0x14(s0)
  andi  t0, t0, 0x20                # LSR.THRE
  beqz  t0, 2b
  sw    t1, 0(s0)
  addi  a0, a0, 1
  j     1b
3:ret

  .section .rodata
msg_ready:      .asciz "\r\nW1 loader ready\r\n"
msg_magic:      .ascii "W1LD"
msg_ok:         .asciz "OK\r\n"
msg_bad_header: .asciz "BAD HEADER\r\n"
msg_bad_crc:    .asciz "BAD CRC\r\n"
