/* a program for mipsim: everything one after another from TEXT_AT (--defsym) */
ENTRY(_start)
SECTIONS
{
	. = TEXT_AT;
	.text : { *(.text.start) *(.text .text.*) } :text
	. = ALIGN(16);
	.rodata : { *(.rodata .rodata.*) } :data
	.data : { *(.data .data.*) *(.sdata .sdata.*) } :data
	_gp = . + 0x7FF0;
	.bss : { *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON) . = ALIGN(16); } :data
	_end = .;
	/DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.comment) *(.pdr) *(.gnu.attributes) *(.note*) *(.eh_frame*) }
}
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
