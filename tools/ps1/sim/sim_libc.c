/*
 *    sim_libc.c: the C library's memory and files for the programs mipsim runs (the rest: ports/ps1/game/libc.c)
 *
 *    license:BSD-3-Clause
 */
#include "sim.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- memory: never given back but to grow the last piece ---- */

extern uint8_t _end[];
static uint32_t heap, last_piece;

void *malloc(size_t size)
{
	const uint32_t end = sim_call(0, 0, 0, SIM_MEMORY_END) - 0x20000u;    /* (the stack's) */

	if (!heap)
		heap = ((uint32_t)_end + 31u) & ~15u;
	size = (size + 15u) & ~15u;
	if (size > end - heap)
		return NULL;
	*(uint32_t *)heap = size;
	last_piece = heap + 16u;
	heap += 16u + size;
	return (void *)last_piece;
}

void *calloc(size_t count, size_t size)
{
	return malloc(count * size);    /* (the simulator's memory starts as zeros and none is used twice) */
}

void free(void *piece)
{
	(void)piece;
}

void *realloc(void *piece, size_t size)
{
	void *larger;
	uint32_t before;

	if (!piece)
		return malloc(size);
	before = ((uint32_t *)piece)[-4];
	if (size <= before)
		return piece;
	if ((larger = malloc(size)) != NULL)
		memcpy(larger, piece, before);
	return larger;
}

/* ---- files: a FILE is the host's number of it ---- */

FILE *stdin, *stdout = (FILE *)1, *stderr = (FILE *)2;

FILE *fopen(const char *path, const char *how)
{
	return (FILE *)sim_call((uint32_t)path, how[0] == 'w', 0, SIM_OPEN);
}

int fclose(FILE *file)
{
	return (int)sim_call((uint32_t)file, 0, 0, SIM_CLOSE);
}

size_t fread(void *to, size_t size, size_t count, FILE *file)
{
	return size ? sim_call((uint32_t)file, (uint32_t)to, size * count, SIM_READ) / size : 0u;
}

size_t fwrite(const void *from, size_t size, size_t count, FILE *file)
{
	return size ? sim_call((uint32_t)file, (uint32_t)from, size * count, SIM_WRITE) / size : 0u;
}

int fseek(FILE *file, long to, int from)
{
	return sim_call((uint32_t)file, (uint32_t)to, (uint32_t)from, SIM_SEEK) == 0xFFFFFFFFu ? -1 : 0;
}

long ftell(FILE *file)
{
	return (long)sim_call((uint32_t)file, 0, SEEK_CUR, SIM_SEEK);
}

int fgetc(FILE *file)
{
	uint8_t byte;

	return fread(&byte, 1, 1, file) == 1u ? byte : EOF;
}

int fflush(FILE *file)
{
	(void)file;
	return 0;
}

/* ---- text ---- */

int vfprintf(FILE *file, const char *format, va_list list)
{
	char text[1024];
	const int length = vsnprintf(text, sizeof text, format, list);

	fwrite(text, 1, (size_t)length < sizeof text ? (size_t)length : sizeof text - 1u, file);
	return length;
}

int fprintf(FILE *file, const char *format, ...)
{
	va_list list;
	int length;

	va_start(list, format);
	length = vfprintf(file, format, list);
	va_end(list);
	return length;
}

int printf(const char *format, ...)
{
	va_list list;
	int length;

	va_start(list, format);
	length = vfprintf(stdout, format, list);
	va_end(list);
	return length;
}

int fputs(const char *text, FILE *file)
{
	fwrite(text, 1, strlen(text), file);
	return 0;
}

int fputc(int byte, FILE *file)
{
	const uint8_t one = (uint8_t)byte;

	return fwrite(&one, 1, 1, file) == 1u ? one : EOF;
}
