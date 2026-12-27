/* the system layer and Sony's libraries as one object: what belongs to a save state (state.c) lies between marks */
SECTIONS {
  .text : { *(.text) *(.text.*) }
  .rodata : { *(.rodata) *(.rodata.*) }
  .data : { *(.data.ns) . = ALIGN(32); st_d0 = .; *(.data) *(.data.*) . = ALIGN(16); st_d1 = .; }
  .bss : { *(.bss.ns) . = ALIGN(32); st_b0 = .; *(.bss) *(COMMON) . = ALIGN(32); st_r0 = .; *(.bss.raw) . = ALIGN(16); st_r1 = .; }
}
