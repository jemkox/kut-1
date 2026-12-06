/* bench/soc/ram.ld -- a program in the SoC's RAM (the boot ROM jumps to
   0x8000_0000, the testbench preloads the image there). For doom/crt0_rv32.S. */
ENTRY(_start)
SECTIONS {
  . = 0x80000000;
  .text : { *(.text._start) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.* .srodata .srodata.*) }
  .data : { *(.data .data.* .sdata .sdata.*) }
  __global_pointer$ = . + 0x800;
  .bss (NOLOAD) : {
    __bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4);
  }
  __bss_size = . - __bss_start;
  .init_array : { __init_array_start = .; KEEP (*(.init_array .init_array.*)) __init_array_end = .; }
  .fini_array : { __fini_array_start = .; KEEP (*(.fini_array .fini_array.*)) __fini_array_end = .; }
  __heap_start__ = .;
  __heap_end__ = 0x81E00000;
  __stack = 0x81F00000;
  __tls_base = 0;
}
