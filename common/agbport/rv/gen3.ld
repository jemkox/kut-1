/*
 * gen3.ld — w1_soc Gen 3 link script for pokeemerald RV32 port.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a spec;
 * reviewed.
 * SPDX-License-Identifier: Apache-2.0
 */

ENTRY(_start)

SECTIONS
{
  . = 0x80000000;

  .text :
  {
    *(.text._start)
    *(.text)
    *(.text.*)
  }

  .rodata :
  {
    *(.rodata)
    *(.rodata.*)
    *(.srodata)
    *(.srodata.*)
    *(script_data)
  }

  .data :
  {
    *(.data)
    *(.data.*)
    *(.sdata)
    *(.sdata.*)
    __global_pointer$ = . + 0x800;
  }

  .bss (NOLOAD) :
  {
    __bss_start = .;
    *(.sbss)
    *(.sbss.*)
    *(.bss)
    *(.bss.*)
    *(COMMON)
    *(common_data)
    *(iwram_data)
    *(.bss.code)
    __bss_end = .;
  }

  .init_array :
  {
    *(.init_array)
    *(.init_array.*)
  }

  ASSERT(. < 0x81000000, "program too large")

  . = 0x81100000;
  ewram (NOLOAD) :
  {
    *(ewram_data)
  }
  ASSERT(. <= 0x81140000, "ewram_data too large")

  __heap_start = 0x81150000;
  __heap_end = 0x81E00000;
  __stack = 0x81F00000;

  /DISCARD/ :
  {
    *(.pseudo.*)
  }
}
