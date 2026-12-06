# boot_ram.S — boot ROM stub for simulation: wait for SYSCTL.RAM_READY, then
# jump to the image the testbench preloaded at the start of RAM. (The real
# boot ROM will copy the image from NAND first, contract §8-§9.)
  .option norvc
  .include "tests/soc/platform.inc"
  .section .text
  .globl _start
_start:
#ifndef W1_TEST_SKIP_ROM_CHECK          /* only platform_guard_test: Zephyr's own check */
  PLATFORM_CHECK                    # the platform ID (platform.inc)
#endif
  li    t0, 0x10005000              # SYSCTL
1:lw    t1, 0x0C(t0)                # STATUS
  andi  t1, t1, 2                   # RAM_READY
  beqz  t1, 1b
  li    t0, 0x80000000
  jr    t0
