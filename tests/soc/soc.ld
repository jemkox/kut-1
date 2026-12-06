/* Watch 1 SoC test programs: code and constants in the boot ROM. */
OUTPUT_ARCH(riscv)
ENTRY(_start)
SECTIONS
{
  . = 0x00010000;
  .text   : { *(.text.init) *(.text*) }
  .rodata : { *(.rodata*) *(.srodata*) }
  /DISCARD/ : { *(.data*) *(.sdata*) *(.bss*) *(.sbss*) *(.comment) *(.riscv.attributes) }
}
