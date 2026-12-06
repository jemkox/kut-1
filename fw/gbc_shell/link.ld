/* link.ld — the GBC console shell firmware in the controller's 16 KB RAM:
   code and data from 0, the stack at the top (start.S) */
ENTRY(_start)
SECTIONS {
  . = 0x0;
  .text : { *(.text.start) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.* .srodata .srodata.*) }
  .data : { *(.data .data.* .sdata .sdata.*) }
  . = ALIGN(4);
  __bss_start = .;
  .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
  . = ALIGN(4);
  __bss_end = .;
  ASSERT(__bss_end <= 0x3800, "shell firmware: leave 2 KB for the stack")
}
