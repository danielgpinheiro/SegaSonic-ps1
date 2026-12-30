/*
 *    tables_ps1.c: runs in mipsim: the game's own loader (runtime/src/tables.c) makes the tables as the PS1 has them, and
 *    this writes what it made
 *
 *    license:BSD-3-Clause
 *    tables.elf ASSETS OUTPUT. The output, 32-bit words: "SSTB", the memory's first and last address, the pieces, the tables,
 *    the functions; for each piece its address, its bytes, its place in the program's data and its records' bytes; for
 *    each table the address of its pointer, the pointer, its name's length and its name (in whole words); for each function
 *    its address; then the memory. tools/ps1/pack/program.py links it twice, at two addresses: what is not the same in
 *    the two is a pointer.
 */
#include "sim.h"

#include "../../../runtime/src/tables.c"

static FILE *output;
static uint32_t whole;    /* the program's data's bytes: the loader lets it go */

/* a piece's bytes with the values the loader keeps past its end (copy_values), which the game reads */
static uint32_t bytes_of(const made_records *records)
{
	uint32_t count = records->count;

	if (is_plain(records->kind) && (whole - records->place) / records->kind->bytes - count >= VALUES_PAST)
		count += VALUES_PAST;
	return count * records->kind->size;
}

static void put(uint32_t word)
{
	fwrite(&word, 4, 1, output);
}

int main(void)
{
	static char path[512];
	uint32_t first = 0xFFFFFFFFu, last = 0;

	sim_call(0, (uint32_t)path, sizeof path, SIM_ARGUMENT);
	if (game_data_load(path) != GAME_DATA_LOADED)
		return 1;
	sim_call(1, (uint32_t)path, sizeof path, SIM_ARGUMENT);
	if (!(output = fopen(path, "wb")))
		return 2;
	whole = data_image_size;
	game_tables_attach();
	for (size_t i = 0; i < made_count; i++)
	{
		const uint32_t at = (uint32_t)made[i].made, end = at + bytes_of(&made[i]);

		first = at < first ? at : first;
		last = end > last ? end : last;
	}
	for (size_t i = 0; i < game_table_count; i++)
	{
		const uint32_t at = (uint32_t)*game_tables[i].data;

		first = at < first ? at : first;
		last = at + 0x1000u > last ? at + 0x1000u : last;
	}
	fwrite("SSTB", 4, 1, output);
	put(first);
	put(last);
	put(made_count);
	put(game_table_count);
	put(game_function_count);
	for (size_t i = 0; i < made_count; i++)
	{
		put((uint32_t)made[i].made);
		put(bytes_of(&made[i]));
		put(made[i].place);
		put(made[i].kind->size);
	}
	for (size_t i = 0; i < game_table_count; i++)
	{
		static char name[64];
		const uint32_t length = strlen(game_tables[i].name);

		memset(name, 0, sizeof name);
		memcpy(name, game_tables[i].name, length < sizeof name ? length : sizeof name - 1u);
		put((uint32_t)game_tables[i].data);
		put((uint32_t)*game_tables[i].data);
		put((length + 4u) & ~3u);
		fwrite(name, 1, (length + 4u) & ~3u, output);
	}
	for (size_t i = 0; i < game_function_count; i++)
		put((uint32_t)game_functions[i].function);
	fwrite((void *)first, 1, last - first, output);
	fclose(output);
	return 0;
}
