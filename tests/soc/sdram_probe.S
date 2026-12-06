# sdram_probe.S — boot ROM for boards: tests the RAM from the ROM, past the
# caches, and prints what it finds over UART0 at 115200 baud (docs/watch1/
# BRINGUP.md). Runs no code from RAM and uses no stack, so it works however
# broken the RAM is. Build with `make soc_bitstream SOC_ROM=probe`.
#
#   words   1 MB of words, each its address xor a constant, written, then
#           read back: the count of wrong words and the first 8 (address,
#           written, read)
#   bytes   four byte stores into one word, then 1 MB of other RAM read so
#           the line leaves the cache: the word read back (want 44332211)
#   halves  the same with two halfword stores (want BBBBAAAA)
  .option norvc
  .include "tests/soc/platform.inc"
  .equ UART0,   0x10000000
  .equ SYSCTL,  0x10005000
  .equ RAM,     0x80000000
  .equ SPAN,    0x00100000          # 1 MB, more than all the caches

  .section .text
  .globl _start
_start:
  PLATFORM_CHECK
  li    t0, SYSCTL
1:lw    t1, 0x0C(t0)                # STATUS.RAM_READY
  andi  t1, t1, 2
  beqz  t1, 1b
  lw    t1, 0x08(t0)                # UART0 divisor from SYS_CLK_HZ, as the loader
  li    t2, 16 * 115200
  srli  t3, t2, 1
  add   t1, t1, t3
  divu  t1, t1, t2
  li    s0, UART0
  li    t0, 0x83
  sw    t0, 12(s0)
  andi  t2, t1, 0xFF
  sw    t2, 0(s0)
  srli  t2, t1, 8
  sw    t2, 4(s0)
  li    t0, 3
  sw    t0, 12(s0)

  la    a0, msg_hello
  jal   ra, puts

  # ---- words ----
  li    s5, 0x5A5AC3C3
  li    s1, RAM
  li    s2, RAM + SPAN
1:xor   t1, s1, s5
  sw    t1, 0(s1)
  addi  s1, s1, 4
  bltu  s1, s2, 1b
  li    s1, RAM
  li    s3, 0                       # wrong words
2:lw    t3, 0(s1)
  xor   t1, s1, s5
  beq   t3, t1, 3f
  addi  s3, s3, 1
  li    t0, 8
  bgtu  s3, t0, 3f
  mv    s6, t1                      # print "  addr wrote read"
  mv    s7, t3
  la    a0, msg_sp
  jal   ra, puts
  mv    a0, s1
  jal   s11, puthex
  la    a0, msg_sp
  jal   ra, puts
  mv    a0, s6
  jal   s11, puthex
  la    a0, msg_sp
  jal   ra, puts
  mv    a0, s7
  jal   s11, puthex
  la    a0, msg_nl
  jal   ra, puts
3:addi  s1, s1, 4
  bltu  s1, s2, 2b
  la    a0, msg_words
  jal   ra, puts
  mv    a0, s3
  jal   s11, puthex
  la    a0, msg_nl
  jal   ra, puts

  # ---- bytes ----
  li    s1, RAM
  sw    zero, 0(s1)
  li    t1, 0x11
  sb    t1, 0(s1)
  li    t1, 0x22
  sb    t1, 1(s1)
  li    t1, 0x33
  sb    t1, 2(s1)
  li    t1, 0x44
  sb    t1, 3(s1)
  jal   s10, evict
  lw    s6, 0(s1)
  la    a0, msg_bytes
  jal   ra, puts
  mv    a0, s6
  jal   s11, puthex
  la    a0, msg_nl
  jal   ra, puts

  # ---- halves ----
  sw    zero, 4(s1)
  li    t1, 0xAAAA
  sh    t1, 4(s1)
  li    t1, 0xBBBB
  sh    t1, 6(s1)
  jal   s10, evict
  lw    s6, 4(s1)
  la    a0, msg_halves
  jal   ra, puts
  mv    a0, s6
  jal   s11, puthex
  la    a0, msg_nl
  jal   ra, puts

  la    a0, msg_done
  jal   ra, puts
9:j     9b

# read 1 MB of RAM above the first one, so earlier lines leave the caches;
# returns through s10
evict:
  li    t4, RAM + SPAN
  li    t5, RAM + 2 * SPAN
1:lw    t1, 0(t4)
  addi  t4, t4, 32
  bltu  t4, t5, 1b
  jr    s10

# print a0 as 8 hex digits; returns through s11
puthex:
  mv    t6, a0
  li    t5, 28
1:srl   t1, t6, t5
  andi  t1, t1, 15
  li    t2, 10
  blt   t1, t2, 2f
  addi  t1, t1, 'A' - 10 - '0'
2:addi  t1, t1, '0'
3:lw    t0, 0x14(s0)
  andi  t0, t0, 0x20                # LSR.THRE
  beqz  t0, 3b
  sw    t1, 0(s0)
  addi  t5, t5, -4
  bgez  t5, 1b
  jr    s11

# print the string at a0
puts:
1:lbu   t1, 0(a0)
  beqz  t1, 3f
2:lw    t0, 0x14(s0)
  andi  t0, t0, 0x20
  beqz  t0, 2b
  sw    t1, 0(s0)
  addi  a0, a0, 1
  j     1b
3:ret

  .section .rodata
msg_hello:  .asciz "\r\nW1 SDRAM probe\r\n"
msg_sp:     .asciz " "
msg_nl:     .asciz "\r\n"
msg_words:  .asciz "words wrong (of 262144): "
msg_bytes:  .asciz "bytes  (want 44332211): "
msg_halves: .asciz "halves (want BBBBAAAA): "
msg_done:   .asciz "probe done\r\n"
