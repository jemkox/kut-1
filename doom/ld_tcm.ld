/* doom/ld_tcm.ld -- doom/ld.ld plus the v2 core's TCMs (bare harness map:
   ITCM 0x2000_0000, DTCM 0x2001_0000, 8 KB each). .itcm / .dtcm_data are
   loaded at 0xF_0000 / 0xF_2000 (below .data) and copied in by w1_tcm_init()
   (include/w1/tcm.h).
   Functions named in itcm_text.ld (-ffunction-sections builds) go to the
   ITCM too; -Wl,--defsym=W1_DTCM_STACK=1 puts the stack at the top of
   the DTCM.
   Original notes: flat RV32 link for the Doom ELF testbench.
   Text at 0 (loader writes from address 0 upward).
   WAD is loaded by the runner as a separate blob at 0x00C0_0000.
   Heap: after bss up to 0x00B0_0000; stack region 0x00B0_0000..0x00BF_0000
   (grows down from __stack), below the WAD. */
ENTRY(_start)
SECTIONS {
  /* the TCM sections come first: an input section goes to the first
     output section that matches it, and .text takes .text.* */
  .itcm 0x20000000 : AT(0x000F0000) {
    __itcm_start = .;
    *(.itcm .itcm.*)
    /* chosen functions of a -ffunction-sections build (CoreMark: placement,
       not source changes): itcm_text.ld, written by the Makefile */
    INCLUDE itcm_text.ld
    . = ALIGN(4);
    __itcm_end = .;
  }
  __itcm_load_start = LOADADDR(.itcm);
  .dtcm_data 0x20010000 : AT(0x000F2000) {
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
  ASSERT(__itcm_end <= 0x20002000, "ITCM overflow")
  ASSERT(__dtcm_bss_end <= 0x20011800, "DTCM data overflows into the 2 KB kept for the stack")
  . = 0x0;
  .text : { *(.text .text.*) *(.srodata .srodata.*) }
  ASSERT(. <= 0x000F0000, "text overlaps the TCM load images at 0xF_0000")
  . = 0x00100000;
  .data : {
    __data_start = .;
    __data_source = .;
    *(.data .data.* .rodata .rodata.* .sdata .sdata.*)
  }
  __data_size = . - __data_start;
  __global_pointer$ = __data_start + 0x800;
  __probe_gp__ = __global_pointer$;
  .bss (NOLOAD) : {
    __bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)   /* .sbss too: crt0 must zero it (gametic/maketic live there) */
    . = ALIGN(4);
  }
  __bss_size = . - __bss_start;
  .init_array : {
    __init_array_start = .;
    KEEP (*(.init_array .init_array.*))
    __init_array_end = .;
  }
  .fini_array : {
    __fini_array_start = .;
    KEEP (*(.fini_array .fini_array.*))
    __fini_array_end = .;
  }
  __heap_start__ = .;
  __heap_end__ = 0x00B00000;
  __stack = DEFINED(W1_DTCM_STACK) ? 0x20012000 : 0x00BF0000;
  __tls_base = 0;
}
