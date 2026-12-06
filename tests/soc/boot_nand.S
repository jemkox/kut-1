# boot_nand.S — start of the NAND boot ROM (boot_nand.c): the stack in the
# DTCM (contract §4: "Boot ROM stack"; the v2 core), then C. The ROM has no
# .data or .bss (tests/soc/soc.ld), so the C code keeps its state on the stack.
  .option norvc
  .include "tests/soc/platform.inc"
  .section .text.init
  .globl _start
_start:
  PLATFORM_CHECK                    # the platform ID (platform.inc)
  li    sp, 0x00032000              # top of the 8 KB DTCM
  call  boot_main
1:wfi
  j     1b

# boot_jump(entry): into the loaded image with interrupts disabled (they
# were never enabled), after FENCE.I so no stale instruction is fetched
  .section .text
  .globl boot_jump
boot_jump:
  fence
  fence.i
  jr    a0
