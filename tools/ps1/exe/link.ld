/* The PS1's program (link.py fills the words in capitals): the EXE, then the room where one stage's code and data are at a time.
   After nugget's ps-exe.ld (MIT, the PCSX-Redux authors). */
ENTRY(_start)
MEMORY {
	loader : ORIGIN = 0x8000F800, LENGTH = 2048
	ram (rwx) : ORIGIN = 0x80010000, LENGTH = RAM_SIZE - 0x10000
	scratch : ORIGIN = 0x1F800000, LENGTH = 0x400
}
__ram_top = 0x80000000 + RAM_SIZE;
__sp = __ram_top - 0x100;
__stack_start = __ram_top;
PROVIDE(__stack_reserve = 0);
__bss_len = __bss_end - __bss_start;
SECTIONS
{
	.header : {
		BYTE(80) BYTE(83) BYTE(45) BYTE(88) BYTE(32) BYTE(69) BYTE(88) BYTE(69)
		LONG(0) LONG(0)
		LONG(ABSOLUTE(_start)) LONG(0)
		LONG(0x80010000) LONG(__file_end - 0x80010000)
		LONG(0) LONG(0) LONG(0) LONG(0)
		LONG(__sp) LONG(0)
		. = 0x800;
	} > loader
	.text 0x80010000 : {
		*(.start) KEEP(*(.init)) KEEP(*(.fini))
		RESIDENT.text
		*(NOT_STAGES .text NOT_STAGES .text.*) *(.text_* .ramtext)
		. = ALIGN(16);
	} > ram
	.rodata : {
		RESIDENT.rodata
		*(NOT_STAGES .rodata NOT_STAGES .rodata.*)
		. = ALIGN(4);
		ps1_stages = .; STAGE_LIST
		. = ALIGN(16);
		__preinit_array_start = .; KEEP(*(.preinit_array)) __preinit_array_end = .;
		__init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) KEEP(*(SORT(.ctors.*))) KEEP(*(.ctors)) __init_array_end = .;
		__fini_array_start = .; KEEP(*(.fini_array)) KEEP(*(SORT(.fini_array.*))) __fini_array_end = .;
		__build_id = .; *(.note.gnu.build-id) __build_id_end = .;
	} > ram
	.data : {
		__data_start = .;
		*(.data .data.*) *(.sdata .sdata.*) *(.common.*)
		. = ALIGN(2048);
		__data_end = .;
		__file_end = .;
	} > ram
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.sbss .sbss.*) *(.bss .bss.*) *(COMMON)
		. = ALIGN(16);
		__bss_end = .;
	} > ram
	__room = __bss_end;
	__room_end = __room + ALIGN(ROOM_BYTES, 2048);
STAGES
	/* the pictures' data, then psyqo's heap */
	__arena_start = __room_end;
	__arena_end = __ram_top - HEAP_LEAST;
	__heap_base = __arena_end;
	__heap_start = __arena_end;
	ASSERT(__arena_start + 0x40000 <= __arena_end, "the program is too large for the RAM")
	.scratchpad 0x1F800000 (NOLOAD) : { *(.scratchpad) } > scratch
	/DISCARD/ : { *(.reginfo) *(.MIPS.abiflags) *(.comment) *(.pdr) *(.gnu.attributes) *(.note.GNU-stack) *(.eh_frame*) *(.gnu.lto_*) *(.gnu_debuglink)
		*(.rel.*) *(.rela.*) *(.plt) *(.iplt) }
}
