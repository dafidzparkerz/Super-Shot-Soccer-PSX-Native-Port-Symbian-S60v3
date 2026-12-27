/* everything: the code between two marks. Constants of the system layer lie with it */
SECTIONS {
  .text : { st_c0 = .; . = ALIGN(32); *(SORT(.text.h.*))
@HOT@
 *(.text) *(.text.*) *(.rodata) *(.rodata.*) . = ALIGN(4); st_c1 = .; }
  .data : { *(.data.ns) . = ALIGN(32); st_d0 = .; *(.data) *(.data.*) . = ALIGN(16); st_d1 = .; }
  .bss : { *(.bss.ns) . = ALIGN(32); st_b0 = .; *(.bss) *(COMMON) . = ALIGN(32); st_r0 = .; *(.bss.raw) . = ALIGN(16); st_r1 = .; }
}
