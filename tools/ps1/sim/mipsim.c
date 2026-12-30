/*
 *    mipsim.c: runs a program built for the PS1's CPU on the host, for the port's tools and tests
 *
 *    license:BSD-3-Clause
 *    Usage: mipsim [--ram MB] [--profile FILE [--for FUNCTION]] [--limit MILLIONS] [--guards FILE] PROGRAM.elf [ARGUMENT ...]
 *    --guards: the words 5AFEBAD5 of the program are marks that nothing should read; who does is written to the file, once an instruction.
 *    An R3000A's integer instructions with branch and load delay slots, and nothing of the machine around it: no GTE,
 *    no hardware registers, no BIOS. The program asks the host through 'syscall', the call's number in v0 (sim.h).
 *    It stops at what a PS1 would stop at: an address not aligned or outside the memory, an unknown instruction; and at
 *    an instruction that reads a register in its load's delay slot, which a real one would read late.
 *
 *    The cycles are an estimate, to compare one version of the code with another and to find what is slow; the console
 *    is what measures. The model: an instruction 1; a load from the main memory LOAD_RAM more; a store through a write
 *    buffer of 4; a 4 KB instruction cache of 16-byte lines, a line filled from the word missed to its end; a
 *    multiplication or division waited for when its result is read.
 */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOAD_RAM     5u
#define STORE_RAM    4u
#define FILL_FIRST   5u
#define FILL_MORE    1u
#define SCRATCHPAD   0x1F800000u

enum { CALL_EXIT = 1, CALL_WRITE, CALL_OPEN, CALL_READ, CALL_SEEK, CALL_CLOSE, CALL_CYCLES, CALL_ARGUMENT, CALL_MEMORY_END, CALL_INSTRUCTIONS, CALL_FORBID, CALL_ALLOW, CALL_HASH, CALL_HASH_BYTES, CALL_HASH_CELLS };

static uint8_t *ram, scratch[1024];
static uint32_t ram_size = 2u << 20;
static uint32_t reg[32], hi, lo, pc, next_pc;
static uint64_t cycles, instructions, limit = ~0ull;
static uint32_t cache_tag[256];
static uint64_t busy_until, stores[4];
static unsigned store_at;
static FILE *files[32];
static int argument_count;
static char **arguments;

typedef struct { uint32_t address, size; const char *name; uint64_t cycles, instructions, calls; uint64_t for_cycles, for_calls; } symbol;
static symbol *symbols;
static uint32_t symbol_count;
static uint32_t *symbol_of;    /* by instruction, one more than its number */
static uint32_t text_first, text_words;
static bool profiling;
static const char *leaf_name;    /* a function that calls nothing: whom its cycles are for */

static const symbol *symbol_at(uint32_t address)
{
	const uint32_t word = (address - text_first) / 4u;

	return word < text_words && symbol_of[word] ? &symbols[symbol_of[word] - 1u] : NULL;
}

static void place(char *text, size_t size, uint32_t address)
{
	const symbol *s = symbol_at(address);

	snprintf(text, size, s ? "%08" PRIx32 " %s+0x%" PRIx32 : "%08" PRIx32, address, s ? s->name : "", s ? address - s->address : 0u);
}

static void stop(const char *why, uint32_t address)
{
	char at[256], from[256];

	place(at, sizeof at, pc);
	place(from, sizeof from, reg[31]);
	fflush(stdout);
	fprintf(stderr, "mipsim: %s %08" PRIx32 " at %s, called from %s, after %" PRIu64 " instructions\n", why, address, at, from, instructions);
	for (int r = 0; r < 32; r++)
		fprintf(stderr, "%s%08" PRIx32, r % 8 ? " " : "\n  ", reg[r]);
	/* (what on the stack looks like return addresses) */
	fprintf(stderr, "\n");
	for (uint32_t sp = reg[29] & 0x1FFFFFFCu, seen = 0; sp + 4u <= ram_size && seen < 24u; sp += 4u)
	{
		uint32_t word;

		memcpy(&word, ram + sp, 4);
		if ((word & 3u) == 0u && symbol_at(word) && symbol_at(word)->address != word)
		{
			place(at, sizeof at, word);
			fprintf(stderr, "  stack %s\n", at);
			seen++;
		}
	}
	exit(100);
}

/* what the program may not read or write (a stage's data that is not in memory), but for a part of it */
static uint32_t forbidden_from = 0xFFFFFFFFu, forbidden_to, allowed_from[3], allowed_to[3];

static bool not_there(uint32_t address)
{
	return address >= forbidden_from && address < forbidden_to && (address < allowed_from[0] || address >= allowed_to[0])
		&& (address < allowed_from[1] || address >= allowed_to[1]) && (address < allowed_from[2] || address >= allowed_to[2]);
}

static uint8_t *guarded;    /* a byte a word of the memory: 1 a mark, 2 said */
static FILE *guards;

static void guard_read(uint32_t address)
{
	const uint32_t here = (pc & 0x1FFFFFFFu) >> 2;
	char at[256], from[256];

	if (guarded[here] & 2u)
		return;
	guarded[here] |= 2u;
	place(at, sizeof at, pc);
	place(from, sizeof from, reg[31]);
	fprintf(guards, "  %08" PRIx32 " read at %s, called from %s, after %" PRIu64 " instructions\n", address, at, from, instructions);
}

static uint8_t *memory(uint32_t address, uint32_t bytes, bool *is_ram)
{
	const uint32_t physical = address & 0x1FFFFFFFu;

	if (address & (bytes - 1u))
		stop("not aligned:", address);
	if (physical >= SCRATCHPAD && physical - SCRATCHPAD < sizeof scratch && address < 0xA0000000u)
	{
		*is_ram = false;
		return scratch + (physical - SCRATCHPAD);
	}
	if (physical >= ram_size || physical < 0x1000u || address < 0x80000000u)
		stop("outside the memory:", address);
	if (not_there(address))
		stop("data that is not in memory:", address);
	*is_ram = true;
	if (guarded && (guarded[physical >> 2] & 1u))
		guard_read(address);
	return ram + physical;
}

static uint8_t *host_memory(uint32_t address, uint32_t size)
{
	const uint32_t physical = address & 0x1FFFFFFFu;

	if (physical > ram_size || size > ram_size - physical)
		stop("a call's memory is outside:", address);
	return ram + physical;
}

static uint32_t word_at(uint32_t address)
{
	uint32_t word;

	memcpy(&word, host_memory(address, 4u), 4);
	return word;
}

/* ports/ps1/test/state_compact.c's hash_members, done here: in the simulator it was most of a run. 'rows' and 'record' are
   the program's addresses; the objects are 'most' of 'each' bytes from 'objects' */
#define STEP(hash, value) (((hash) ^ (value)) * 0x01000193u)

static uint32_t hash_members(uint32_t hash, uint32_t rows, uint32_t record, const uint32_t objects[3])
{
	for (; word_at(rows + 4u); rows += 16u)
	{
		const uint32_t from = record + word_at(rows), sizes = word_at(rows + 8u), each = sizes & 0xFFFFu, inside = word_at(rows + 12u);
		const uint32_t count = word_at(rows + 4u);
		uint32_t value, number;

		for (number = 0; number < count; number++)
			switch (sizes >> 16)
			{
			case 1u:
				value = 0;
				memcpy(&value, host_memory(from + number * each, each), each);
				hash = STEP(hash, value);
				break;
			case 2u:
				value = word_at(from + number * 4u);
				hash = STEP(hash, !value ? 0u : value - objects[0] < objects[1] * objects[2] ? (value - objects[0]) / objects[2] + 2u : 1u);
				break;
			case 3u:
				hash = STEP(hash, word_at(from + number * 4u) != 0u);
				break;
			default:
				hash = hash_members(hash, inside, from + number * each, objects);
				break;
			}
	}
	return hash;
}

static uint32_t hash_bytes(const uint8_t *from, uint32_t size)
{
	uint64_t hash = 0xCBF29CE484222325u, word;
	uint32_t at;

	for (at = 0; at + 8u <= size; at += 8u)
	{
		memcpy(&word, from + at, 8);
		hash = (hash ^ word) * 0x9E3779B97F4A7C15u;
		hash ^= hash >> 29;
	}
	return (uint32_t)(hash ^ hash >> 32);
}

static uint32_t host_call(uint32_t number)
{
	const uint32_t a = reg[4], b = reg[5], c = reg[6];
	uint32_t file;

	switch (number)
	{
	case CALL_WRITE:
		if (a == 1u || a == 2u)
			return (uint32_t)fwrite(host_memory(b, c), 1, c, a == 1u ? stdout : stderr);
		return a < 32u && files[a] ? (uint32_t)fwrite(host_memory(b, c), 1, c, files[a]) : 0u;
	case CALL_OPEN:
		for (file = 3; file < 32u && files[file]; file++)
			;
		if (file == 32u || !(files[file] = fopen((const char *)host_memory(a, 1u), b ? "wb" : "rb")))
			return 0u;
		return file;
	case CALL_READ:
		return a < 32u && files[a] ? (uint32_t)fread(host_memory(b, c), 1, c, files[a]) : 0u;
	case CALL_SEEK:
		if (a >= 32u || !files[a] || fseek(files[a], (long)(int32_t)b, (int)c) != 0)
			return 0xFFFFFFFFu;
		return (uint32_t)ftell(files[a]);
	case CALL_CLOSE:
		if (a < 32u && files[a])
			fclose(files[a]);
		if (a < 32u)
			files[a] = NULL;
		return 0u;
	case CALL_CYCLES:
		return (uint32_t)cycles;
	case CALL_INSTRUCTIONS:
		return (uint32_t)instructions;
	case CALL_ARGUMENT:
		if (a >= (uint32_t)argument_count)
			return 0u;
		snprintf((char *)host_memory(b, c), c, "%s", arguments[a]);
		return 1u;
	case CALL_FORBID:
		forbidden_from = a;
		forbidden_to = b;
		return 0u;
	case CALL_ALLOW:
		allowed_from[c % 3u] = a;
		allowed_to[c % 3u] = b;
		memset(cache_tag, 0, sizeof cache_tag);
		return 0u;
	case CALL_HASH:    /* a: the hash so far, the rows, the record, the objects', their count and their size */
		return hash_members(word_at(a), word_at(a + 4u), word_at(a + 8u), (const uint32_t[3]){ word_at(a + 12u), word_at(a + 16u), word_at(a + 20u) });
	case CALL_HASH_BYTES:
		return hash_bytes(host_memory(a, b), b);
	case CALL_HASH_CELLS:    /* the tile memory's cells unpacked (struct video_cell, 8 bytes each), as the words they are of */
		{
			static uint16_t words[0x10000];
			const uint8_t *cell = host_memory(a, sizeof words * 4u);

			for (file = 0; file < 0x10000u; file++, cell += 8)
				words[file] = (uint16_t)(cell[0] | (cell[1] << 8) | (cell[6] << 13) | (cell[4] << 14) | (cell[5] << 15));
			return hash_bytes((const uint8_t *)words, sizeof words);
		}
	case CALL_MEMORY_END:
		return 0x80000000u + ram_size;
	default:
		stop("an unknown call:", number);
		return 0u;
	}
}

static void run(void)
{
	uint32_t load_register = 0, load_value = 0;    /* the load in flight */
	symbol *in = NULL;

	for (;;)
	{
		const uint32_t at = pc, physical = at & 0x1FFFFFFFu;
		const uint64_t started = cycles;
		uint32_t code, s, t, address, now_register = 0, now_value = 0, after;
		unsigned rs, rt, rd;
		uint32_t write_register = 0, write_value = 0;
		bool is_ram, taken = false;
		uint8_t *data;
		int32_t immediate;

		if ((at & 3u) || physical + 4u > ram_size || physical < 0x1000u)
			stop("a jump outside the memory:", at);
		memcpy(&code, ram + physical, 4);
		if (instructions++ >= limit)
			stop("the limit of instructions", 0);
		if (cache_tag[physical >> 4 & 0xFFu] != (physical >> 4 | 0x80000000u))
		{
			if (not_there(at))
				stop("code that is not in memory:", at);
			cache_tag[physical >> 4 & 0xFFu] = physical >> 4 | 0x80000000u;
			cycles += FILL_FIRST + FILL_MORE * (3u - (physical >> 2 & 3u));
		}
		cycles++;
		rs = code >> 21 & 31u;
		rt = code >> 16 & 31u;
		rd = code >> 11 & 31u;
		immediate = (int16_t)code;
		s = reg[rs];
		t = reg[rt];
		if (load_register)
		{
			const unsigned op = code >> 26;
			const bool reads_t = op == 0u || op == 4u || op == 5u || (op >= 0x28u && op <= 0x2Eu) || op == 0x22u || op == 0x26u;

			/* (lwl and lwr take the value in flight) */
			if ((op == 0x22u || op == 0x26u) && rt == load_register)
				t = load_value;
			else if (reads_t && rt == load_register && !(op == 0u && (code & 0x3Fu) == 0u && code == 0u))
				stop("a register read in its load's delay slot,", rt);
			if (rs == load_register && !(op == 0u && ((code & 0x3Fu) < 4u)) && op != 2u && op != 3u && op != 0xFu)
				stop("a register read in its load's delay slot,", rs);
		}
		pc = next_pc;
		after = next_pc + 4u;
		switch (code >> 26)
		{
		case 0x00:
			switch (code & 0x3Fu)
			{
			case 0x00: write_register = rd; write_value = t << (code >> 6 & 31u); break;
			case 0x02: write_register = rd; write_value = t >> (code >> 6 & 31u); break;
			case 0x03: write_register = rd; write_value = (uint32_t)((int32_t)t >> (code >> 6 & 31u)); break;
			case 0x04: write_register = rd; write_value = t << (s & 31u); break;
			case 0x06: write_register = rd; write_value = t >> (s & 31u); break;
			case 0x07: write_register = rd; write_value = (uint32_t)((int32_t)t >> (s & 31u)); break;
			case 0x08: after = s; taken = true; break;
			case 0x09: write_register = rd; write_value = at + 8u; after = s; taken = true; break;
			case 0x0C:
				if (reg[2] == CALL_EXIT)
					return;
				write_register = 2;
				pc = at;
				write_value = host_call(reg[2]);
				pc = next_pc;
				break;
			case 0x0D:
				pc = at;
				stop("break", code >> 6 & 0xFFFFFu);
				break;
			case 0x10: case 0x12:
				if (busy_until > cycles)
					cycles = busy_until;
				write_register = rd;
				write_value = (code & 0x3Fu) == 0x10u ? hi : lo;
				break;
			case 0x11: hi = s; break;
			case 0x13: lo = s; break;
			case 0x18: case 0x19:
			{
				const bool is_signed = (code & 0x3Fu) == 0x18u;
				const uint64_t product = is_signed ? (uint64_t)((int64_t)(int32_t)s * (int32_t)t) : (uint64_t)s * t;
				const uint32_t size = is_signed && (int32_t)s < 0 ? ~s : s;

				hi = (uint32_t)(product >> 32);
				lo = (uint32_t)product;
				busy_until = cycles + (size < 0x800u ? 6u : size < 0x100000u ? 9u : 13u);
				break;
			}
			case 0x1A:
				if (t == 0u)
					lo = (int32_t)s < 0 ? 1u : 0xFFFFFFFFu, hi = s;
				else if (s == 0x80000000u && t == 0xFFFFFFFFu)
					lo = s, hi = 0u;
				else
					lo = (uint32_t)((int32_t)s / (int32_t)t), hi = (uint32_t)((int32_t)s % (int32_t)t);
				busy_until = cycles + 36u;
				break;
			case 0x1B:
				lo = t ? s / t : 0xFFFFFFFFu;
				hi = t ? s % t : s;
				busy_until = cycles + 36u;
				break;
			case 0x20: case 0x21: write_register = rd; write_value = s + t; break;
			case 0x22: case 0x23: write_register = rd; write_value = s - t; break;
			case 0x24: write_register = rd; write_value = s & t; break;
			case 0x25: write_register = rd; write_value = s | t; break;
			case 0x26: write_register = rd; write_value = s ^ t; break;
			case 0x27: write_register = rd; write_value = ~(s | t); break;
			case 0x2A: write_register = rd; write_value = (int32_t)s < (int32_t)t; break;
			case 0x2B: write_register = rd; write_value = s < t; break;
			default: pc = at; stop("an unknown instruction", code);
			}
			break;
		case 0x01:
			if (rt & 0x10u)
				write_register = 31, write_value = at + 8u;
			if ((rt & 1u) ? (int32_t)s >= 0 : (int32_t)s < 0)
				after = at + 4u + ((uint32_t)immediate << 2), taken = true;
			break;
		case 0x02: after = (at & 0xF0000000u) | (code & 0x3FFFFFFu) << 2; taken = true; break;
		case 0x03: write_register = 31; write_value = at + 8u; after = (at & 0xF0000000u) | (code & 0x3FFFFFFu) << 2; taken = true; break;
		case 0x04: if (s == t) after = at + 4u + ((uint32_t)immediate << 2), taken = true; break;
		case 0x05: if (s != t) after = at + 4u + ((uint32_t)immediate << 2), taken = true; break;
		case 0x06: if ((int32_t)s <= 0) after = at + 4u + ((uint32_t)immediate << 2), taken = true; break;
		case 0x07: if ((int32_t)s > 0) after = at + 4u + ((uint32_t)immediate << 2), taken = true; break;
		case 0x08: case 0x09: write_register = rt; write_value = s + (uint32_t)immediate; break;
		case 0x0A: write_register = rt; write_value = (int32_t)s < immediate; break;
		case 0x0B: write_register = rt; write_value = s < (uint32_t)immediate; break;
		case 0x0C: write_register = rt; write_value = s & (uint16_t)code; break;
		case 0x0D: write_register = rt; write_value = s | (uint16_t)code; break;
		case 0x0E: write_register = rt; write_value = s ^ (uint16_t)code; break;
		case 0x0F: write_register = rt; write_value = code << 16; break;
		case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: case 0x26:
		{
			const unsigned op = code >> 26 & 7u;
			const uint32_t bytes = op == 0u || op == 4u ? 1u : op == 1u || op == 5u ? 2u : 4u;
			uint32_t word = 0;

			pc = at;
			address = s + (uint32_t)immediate;
			data = memory(op == 2u || op == 6u ? address & ~3u : address, bytes, &is_ram);
			pc = next_pc;
			memcpy(&word, data, bytes);
			if (is_ram)
				cycles += LOAD_RAM;
			now_register = rt;
			switch (op)
			{
			case 0: now_value = (uint32_t)(int32_t)(int8_t)word; break;
			case 1: now_value = (uint32_t)(int32_t)(int16_t)word; break;
			case 2: now_value = (address & 3u) == 3u ? word : (t & (0x00FFFFFFu >> 8u * (address & 3u))) | word << (24u - 8u * (address & 3u)); break;
			case 6: now_value = (address & 3u) == 0u ? word : (t & (0xFFFFFF00u << (24u - 8u * (address & 3u)))) | word >> 8u * (address & 3u); break;
			default: now_value = word; break;
			}
			break;
		}
		case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2E:
		{
			const unsigned op = code >> 26 & 7u;
			uint32_t bytes = op == 0u ? 1u : op == 1u ? 2u : 4u, word;

			pc = at;
			address = s + (uint32_t)immediate;
			data = memory(op == 2u || op == 6u ? address & ~3u : address, bytes, &is_ram);
			pc = next_pc;
			if (op == 2u || op == 6u)
			{
				const uint32_t shift = 8u * (address & 3u);

				memcpy(&word, data, 4);
				word = op == 2u ? (shift == 24u ? t : (word & (0xFFFFFF00u << shift)) | t >> (24u - shift))
					: (shift == 0u ? t : (word & (0x00FFFFFFu >> (24u - shift))) | t << shift);
				memcpy(data, &word, 4);
			}
			else
				memcpy(data, &t, bytes);
			if (is_ram)
			{
				const uint64_t before = stores[(store_at + 3u) & 3u];

				if (stores[store_at] > cycles)
					cycles = stores[store_at];    /* (the buffer is full: its oldest goes out first) */
				stores[store_at] = (before > cycles ? before : cycles) + STORE_RAM;
				store_at = (store_at + 1u) & 3u;
			}
			break;
		}
		default:
			pc = at;
			stop("an unknown instruction", code);
		}
		/* the load before lands after this instruction, unless this one wrote the same register */
		if (load_register && load_register != write_register && load_register != now_register)
			reg[load_register] = load_value;
		if (write_register)
			reg[write_register] = write_value;
		load_register = now_register;
		load_value = now_value;
		reg[0] = 0u;
		next_pc = after;
		if (profiling)
		{
			if (!in || at - in->address >= in->size)
				in = (symbol *)symbol_at(at);
			if (in)
			{
				in->cycles += cycles - started;
				in->instructions++;
				in->calls += at == in->address;
				if (leaf_name && strcmp(in->name, leaf_name) == 0)
				{
					static symbol *whose;

					if (at == in->address && (whose = (symbol *)symbol_at(reg[31])))
						whose->for_calls++;
					if (whose)
						whose->for_cycles += cycles - started;
				}
			}
		}
		(void)taken;
	}
}

static uint32_t get(const uint8_t *at, unsigned bytes)
{
	uint32_t value = 0;

	while (bytes--)
		value = value << 8 | at[bytes];
	return value;
}

static int by_address(const void *a, const void *b)
{
	const symbol *x = a, *y = b;

	return x->address < y->address ? -1 : x->address > y->address;
}

static int by_cycles(const void *a, const void *b)
{
	const symbol *x = a, *y = b;

	return x->cycles > y->cycles ? -1 : x->cycles < y->cycles;
}

static void load_program(const char *path)
{
	FILE *input = fopen(path, "rb");
	uint8_t *file;
	long size;
	uint32_t headers, sections, count;

	if (!input)
	{
		perror(path);
		exit(101);
	}
	fseek(input, 0, SEEK_END);
	size = ftell(input);
	rewind(input);
	file = malloc((size_t)size);
	if (fread(file, 1, (size_t)size, input) != (size_t)size || memcmp(file, "\177ELF\1\1", 6) != 0 || get(file + 18, 2) != 8u)
	{
		fprintf(stderr, "%s: not a little-endian MIPS ELF\n", path);
		exit(101);
	}
	fclose(input);
	pc = get(file + 24, 4);
	headers = get(file + 28, 4);
	count = get(file + 44, 2);
	for (uint32_t h = 0; h < count; h++)
	{
		const uint8_t *header = file + headers + h * get(file + 42, 2);
		const uint32_t address = get(header + 8, 4) & 0x1FFFFFFFu, bytes = get(header + 16, 4), whole = get(header + 20, 4);

		if (get(header, 4) != 1u || whole == 0u)
			continue;
		if (address + whole > ram_size)
		{
			fprintf(stderr, "%s: does not fit in %u bytes: up to %08x\n", path, ram_size, address + whole);
			exit(101);
		}
		memcpy(ram + address, file + get(header + 4, 4), bytes);
		if (get(header + 24, 4) & 1u)
		{
			text_first = 0x80000000u | address;
			text_words = bytes / 4u;
		}
	}
	symbol_of = calloc(text_words + 1u, sizeof *symbol_of);
	sections = get(file + 32, 4);
	for (uint32_t s = 0; s < get(file + 48, 2); s++)
	{
		const uint8_t *section = file + sections + s * 40u, *strings;

		if (get(section + 4, 4) != 2u)
			continue;
		strings = file + get(file + sections + get(section + 24, 4) * 40u + 16, 4);
		symbols = calloc(get(section + 20, 4) / 16u + 1u, sizeof *symbols);
		for (uint32_t at = 0; at < get(section + 20, 4); at += 16u)
		{
			const uint8_t *row = file + get(section + 16, 4) + at;

			if ((row[12] & 15u) == 2u && get(row + 8, 4))
				symbols[symbol_count++] = (symbol){ get(row + 4, 4), get(row + 8, 4), (const char *)strings + get(row, 4), 0, 0, 0, 0, 0 };
		}
	}
	qsort(symbols, symbol_count, sizeof *symbols, by_address);
	for (uint32_t s = 0; s < symbol_count; s++)
		for (uint32_t word = (symbols[s].address - text_first) / 4u, end = word + (symbols[s].size + 3u) / 4u; word < end && word < text_words; word++)
			symbol_of[word] = s + 1u;
}

int main(int argc, char **argv)
{
	const char *profile = NULL;
	int first = 1;

	for (; first + 1 < argc && argv[first][0] == '-'; first += 2)
		if (strcmp(argv[first], "--ram") == 0)
			ram_size = (uint32_t)atoi(argv[first + 1]) << 20;
		else if (strcmp(argv[first], "--profile") == 0)
			profile = argv[first + 1];
		else if (strcmp(argv[first], "--for") == 0)
			leaf_name = argv[first + 1];
		else if (strcmp(argv[first], "--guards") == 0)
			guards = fopen(argv[first + 1], "w");
		else if (strcmp(argv[first], "--limit") == 0)
			limit = strtoull(argv[first + 1], NULL, 10) * 1000000u;
		else
			break;
	if (first >= argc || !(ram = calloc(ram_size, 1)))
	{
		fprintf(stderr, "Usage: mipsim [--ram MB] [--profile FILE [--for FUNCTION]] [--limit MILLIONS] PROGRAM.elf [ARGUMENT ...]\n");
		return 101;
	}
	profiling = profile != NULL;
	argument_count = argc - first - 1;
	arguments = argv + first + 1;
	load_program(argv[first]);
	if (guards)
	{
		guarded = calloc(ram_size / 4u, 1);
		for (uint32_t word = 0; guarded && word < ram_size / 4u; word++)
			guarded[word] = ((const uint32_t *)(const void *)ram)[word] == 0x5AFEBAD5u;
	}
	next_pc = pc + 4u;
	reg[29] = 0x80000000u + ram_size - 16u;
	run();
	fflush(stdout);
	if (profile)
	{
		FILE *output = fopen(profile, "w");

		if (!output)
			return 101;
		qsort(symbols, symbol_count, sizeof *symbols, by_cycles);
		fprintf(output, "# cycles instructions calls function; all: %" PRIu64 " %" PRIu64 "\n", cycles, instructions);
		for (uint32_t s = 0; s < symbol_count && symbols[s].cycles; s++)
			fprintf(output, "%" PRIu64 " %" PRIu64 " %" PRIu64 " %s\n", symbols[s].cycles, symbols[s].instructions, symbols[s].calls, symbols[s].name);
		for (uint32_t s = 0; s < symbol_count; s++)
			if (symbols[s].for_calls)
				fprintf(output, "%" PRIu64 " 0 %" PRIu64 " %s<%s\n", symbols[s].for_cycles, symbols[s].for_calls, leaf_name, symbols[s].name);
		fclose(output);
	}
	return (int)(reg[4] & 0xFFu);
}
