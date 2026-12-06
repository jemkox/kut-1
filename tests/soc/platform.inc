# platform.inc — every Watch 1 boot ROM starts with PLATFORM_CHECK: the
# CPU's platform ID (custom read-only CSR 0xFC0) must match this platform.
# On another core UART0 is set up for 115 200 baud from SYSCTL.SYS_CLK_HZ,
# "W1: platform check failed" goes out, and the CPU stops.
# Uses t0-t3 and a0.
  .macro PLATFORM_CHECK
  csrr  t0, 0xfc0
  li    t1, 0x5EA15EA1
  beq   t0, t1, 9f
  li    t0, 0x10005000              # SYSCTL
  lw    t1, 0x08(t0)                # SYS_CLK_HZ
  li    t2, 16 * 115200
  divu  t1, t1, t2
  bnez  t1, 1f
  li    t1, 1
1:li    t0, 0x10000000              # UART0
  li    t2, 0x80
  sw    t2, 12(t0)                  # LCR.DLAB
  sw    t1, 0(t0)                   # DLL
  sw    zero, 4(t0)                 # DLM
  li    t2, 0x03
  sw    t2, 12(t0)                  # 8N1
  la    a0, 8f
2:lbu   t1, 0(a0)
  beqz  t1, 4f
3:lw    t2, 20(t0)                  # LSR
  andi  t2, t2, 0x20                # THRE
  beqz  t2, 3b
  sw    t1, 0(t0)
  addi  a0, a0, 1
  j     2b
4:wfi
  j     4b
  .pushsection .rodata
8:.asciz "W1: platform check failed\n\n      .--------.\n     /  ;    ;  \\\n    |     ..     |\n    |    .--.    |\n     \\__________/\n"
  .popsection
9:
  .endm
