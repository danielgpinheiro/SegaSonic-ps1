/* logic.elf on the linked data: the common block after the program, then every stage's block. On the PS1 those are at one
   address, one at a time; here each has its own, and mipsim stops at a read of one that would not be there (stages.c) */
ENTRY(_start)
SECTIONS
{
	. = TEXT_AT;
	.text : { *(.text.start) RESIDENT.text *(NOT_STAGES .text NOT_STAGES .text.*) } :text
	. = ALIGN(16);
	.rodata : { RESIDENT.rodata *(NOT_STAGES .rodata NOT_STAGES .rodata.*) stage_blocks = .; BLOCKS } :data
	.data : { *(.data .data.*) *(.sdata .sdata.*) } :data
	.common : { *(.common.*) } :data
	_gp = . + 0x7FF0;
	.bss : { *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON) . = ALIGN(16); } :data
	_stages = .;
STAGES	_stages_end = .;
	. = ALIGN(16);
	_end = .;
	/DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.comment) *(.pdr) *(.gnu.attributes) *(.note*) *(.eh_frame*) }
}
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
