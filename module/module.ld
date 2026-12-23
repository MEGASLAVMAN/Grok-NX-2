/* um segmento por permissao, cada um comecando em pagina propria */
PHDRS { text PT_LOAD FLAGS(5); rodata PT_LOAD FLAGS(4); data PT_LOAD FLAGS(6); dynamic PT_DYNAMIC FLAGS(6); }
SECTIONS {
    . = 0;
    .text : { *(.text .text.*) } :text
    .plt : { *(.plt .iplt) } :text
    . = ALIGN(0x1000);
    .rodata : { *(.rodata .rodata.*) } :rodata
    .hash : { *(.hash) } :rodata
    .dynsym : { *(.dynsym) } :rodata
    .dynstr : { *(.dynstr) } :rodata
    .rela.dyn : { *(.rela.*) } :rodata
    .rela.plt : { *(.rela.plt .rela.iplt) } :rodata
    . = ALIGN(0x1000);
    .data : { *(.data .data.*) } :data
    .got : { *(.got .got.plt .igot.plt) } :data
    .init_array : { KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) } :data
    .dynamic : { *(.dynamic) } :data :dynamic
    .bss : { *(.bss .bss.* COMMON) } :data
    /DISCARD/ : { *(.eh_frame) *(.note.*) *(.comment) }
}
