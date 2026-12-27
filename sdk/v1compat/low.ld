/* An app that keeps addresses in 32 bits: its code and data go to 256 MB, and glibc loads a library where it was linked for, if that
 * place is free. In an lx-run process it is. The memory the app asks for: v1_low.c. Each group below gets pages of its own. */
SECTIONS
{
  . = 0x10000000 + SIZEOF_HEADERS;
  .note : { *(.note*) } .dynsym : { *(.dynsym) } .gnu.version : { *(.gnu.version) } .gnu.version_d : { *(.gnu.version_d) } .gnu.version_r : { *(.gnu.version_r) }
  .gnu.hash : { *(.gnu.hash) } .hash : { *(.hash) } .dynstr : { *(.dynstr) } .rela.dyn : { *(.rela.dyn) } .rela.plt : { *(.rela.plt) }
  .rodata : { *(.rodata*) } .eh_frame_hdr : { *(.eh_frame_hdr) } .eh_frame : { *(.eh_frame) } .gcc_except_table : { *(.gcc_except_table*) }
  . = ALIGN(0x10000);
  .init : { *(.init) } .text : { *(.text*) *(.fast.text*) } .fini : { *(.fini) } .plt : { *(.plt) }
  . = ALIGN(0x10000);
  .tdata : { *(.tdata*) } .tbss : { *(.tbss*) } .init_array : { *(SORT_BY_INIT_PRIORITY(.init_array.*) .init_array) } .fini_array : { *(.fini_array*) }
  .data.rel.ro : { *(.data.rel.ro*) } .dynamic : { *(.dynamic) } .got : { *(.got) } .got.plt : { *(.got.plt) }
  .data : { *(.data*) } .bss : { *(.bss*) *(COMMON) }
}
