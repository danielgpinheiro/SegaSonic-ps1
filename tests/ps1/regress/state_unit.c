/*
 *    state_unit.c: a raw structure's two numbers that look like an address of the program are noted alike wherever macOS puts the
 *    program (REG-065)
 *
 *    license:BSD-3-Clause
 */
#include "../../../ports/headless/state/state_notes.c"

int main(void)
{
	static const state_member raw = { "raw", 0, 8, 1, STATE_RAW, NULL };
	uint64_t seen = 0;

	if (!state_function_count)
		return printf("no function is listed; "), 1;
	/* (the same two numbers: where a function lies now, and where one lay in another run and nothing is) */
	for (size_t i = 0; i < state_function_count; i++)
	{
		const uint64_t word = (uint64_t)(uintptr_t)state_functions[i].function;
		const uint64_t note = note_row(&raw, 1, (const uint8_t *)&word);

		if (i && note != seen)
			return printf("two numbers that are %s's address by chance are noted as that function; ", state_functions[i].name), 1;
		seen = note;
	}
	{
		const uint64_t word = 0x0000700000000010ull;

		if (note_row(&raw, 1, (const uint8_t *)&word) != seen)
			return printf("the same numbers are noted otherwise when no function lies there; "), 1;
	}
	return 0;
}
