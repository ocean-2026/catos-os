/* Guest address-space layout for ce_native32.
 *
 * The sandbox hooks block the int $0x80 mmap/mmap2 family, so the 16 MiB
 * guest region is reserved as a PT_LOAD segment at 0x02000000 instead of by
 * a runtime mmap.  It is demand-zero NOBITS: body is copied in by the runner,
 * bss stays zero, heap / mmap arena / argv / stack / stubs all live here.
 * The guest segment is RWE: the image is mixed code+bss and executes in place.
 */
ENTRY(_start)
PHDRS {
  guest PT_LOAD FLAGS(7) ;
  text  PT_LOAD FLAGS(7) ;
}
SECTIONS {
  . = 0x02000000;
  .guest : { . = 0x1000000; } :guest
  . = 0x08048000;
  .text : { *(.text*) } :text
  .rodata : { *(.rodata*) } :text
  .data : { *(.data*) } :text
  .bss : { *(.bss*) *(COMMON) } :text
  /DISCARD/ : { *(.comment) *(.eh_frame) }
}
