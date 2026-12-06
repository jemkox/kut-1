/* doom/ram_tcm.ld -- bench/soc/ram.ld plus the SoC's TCMs (ITCM 0x0002_0000,
   DTCM 0x0003_0000, 8 KB each) for Doom on the board (make doom_board).
   .itcm and .dtcm_data are carried in the image after .data and copied in by
   w1_tcm_init() (include/w1/tcm.h); the functions in doom/itcm_board.ld (a
   -ffunction-sections build) go to the ITCM. With W1_DTCM_STACK defined
   (-Wl,--defsym=W1_DTCM_STACK=1) the stack is the top of the DTCM. */
ENTRY(_start)
SECTIONS {
  /* the TCM sections come first: an input section goes to the first output
     section that matches it, and .text takes .text.* */
  /* a jump to _start at 0x8000_0000, for boot ROMs that jump there */
  .entry 0x80000000 : AT(0x80000000) { KEEP(*(.text.w1entry)) . = ALIGN(16); }
  .itcm 0x00020000 : AT(0x80000010) {
    __itcm_start = .;
    *(.itcm .itcm.*)
    INCLUDE doom/itcm_board.ld
    . = ALIGN(4);
    __itcm_end = .;
  }
  __itcm_load_start = LOADADDR(.itcm);
  .dtcm_data 0x00030000 : AT(LOADADDR(.itcm) + SIZEOF(.itcm)) {
    __dtcm_data_start = .;
    *(.dtcm_data .dtcm_data.*)
    . = ALIGN(4);
    __dtcm_data_end = .;
  }
  __dtcm_data_load_start = LOADADDR(.dtcm_data);
  .dtcm_bss (NOLOAD) : {
    __dtcm_bss_start = .;
    *(.dtcm_bss .dtcm_bss.*)
    . = ALIGN(4);
    __dtcm_bss_end = .;
  }
  ASSERT(__itcm_end <= 0x00022000, "ITCM overflow")
  ASSERT(__dtcm_bss_end <= 0x00032000, "DTCM overflow")

  /* the program proper, after the TCM images; it loads where it runs (an
     explicit AT: ld would carry the TCM sections' offset on) */
  . = 0x80000010 + SIZEOF(.itcm) + SIZEOF(.dtcm_data);
  . = ALIGN(16);
  .text : AT(ADDR(.text)) { *(.text._start) *(.text .text.*) }
  .rodata : AT(ADDR(.rodata)) { *(.rodata .rodata.* .srodata .srodata.*) }
  .data : AT(ADDR(.data)) { *(.data .data.* .sdata .sdata.*) }
  __global_pointer$ = . + 0x800;
  .bss (NOLOAD) : {
    __bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4);
  }
  __bss_size = . - __bss_start;
  .init_array : AT(ADDR(.init_array)) { __init_array_start = .; KEEP (*(.init_array .init_array.*)) __init_array_end = .; }
  .fini_array : AT(ADDR(.fini_array)) { __fini_array_start = .; KEEP (*(.fini_array .fini_array.*)) __fini_array_end = .; }
  __heap_start__ = .;
  __heap_end__ = 0x81E00000;
  __stack = DEFINED(W1_DTCM_STACK) ? 0x00032000 : 0x81F00000;
  __tls_base = 0;
}
