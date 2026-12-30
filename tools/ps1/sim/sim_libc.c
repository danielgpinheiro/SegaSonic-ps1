/*
 *    sim_libc.c: the C library of the programs mipsim runs: what the port's tools use, no more
 *
 *    license:BSD-3-Clause
 */
/* (or the compiler makes the loops of memcpy and memset calls to themselves) */
#pragma GCC optimize ("no-tree-loop-distribute-patterns")

#include "sim.h"

#include <stdarg.h>
#include <stdbool.h>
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

/* ---- strings ---- */

void *memcpy(void *to, const void *from, size_t size)
{
	uint8_t *t = to;
	const uint8_t *f = from;

	if ((((uint32_t)t | (uint32_t)f) & 3u) == 0u)
		for (; size >= 4u; size -= 4u, t += 4, f += 4)
			*(uint32_t *)t = *(const uint32_t *)f;
	while (size--)
		*t++ = *f++;
	return to;
}

void *memmove(void *to, const void *from, size_t size)
{
	uint8_t *t = to;
	const uint8_t *f = from;

	if (t <= f || t >= f + size)
		return memcpy(to, from, size);
	while (size--)
		t[size] = f[size];
	return to;
}

void *memset(void *to, int value, size_t size)
{
	uint8_t *t = to;

	for (; size && ((uint32_t)t & 3u); size--)
		*t++ = (uint8_t)value;
	for (; size >= 4u; size -= 4u, t += 4)
		*(uint32_t *)t = (uint8_t)value * 0x01010101u;
	while (size--)
		*t++ = (uint8_t)value;
	return to;
}

int memcmp(const void *a, const void *b, size_t size)
{
	const uint8_t *x = a, *y = b;

	for (; size; size--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

size_t strlen(const char *text)
{
	size_t length = 0;

	while (text[length])
		length++;
	return length;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (uint8_t)*a - (uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t size)
{
	for (; size; size--, a++, b++)
		if (*a != *b || !*a)
			return (uint8_t)*a - (uint8_t)*b;
	return 0;
}

char *strcpy(char *to, const char *from)
{
	memcpy(to, from, strlen(from) + 1u);
	return to;
}

char *strcat(char *to, const char *from)
{
	strcpy(to + strlen(to), from);
	return to;
}

char *strchr(const char *text, int wanted)
{
	for (; *text != (char)wanted; text++)
		if (!*text)
			return NULL;
	return (char *)text;
}

/* ---- sorting ---- */

void *bsearch(const void *key, const void *list, size_t count, size_t size, int (*compare)(const void *, const void *))
{
	const uint8_t *first = list;

	while (count)
	{
		const uint8_t *middle = first + count / 2u * size;
		const int side = compare(key, middle);

		if (side == 0)
			return (void *)middle;
		if (side > 0)
			first = middle + size, count -= count / 2u + 1u;
		else
			count /= 2u;
	}
	return NULL;
}

static void swap(uint8_t *a, uint8_t *b, size_t size)
{
	while (size--)
	{
		const uint8_t held = *a;

		*a++ = *b;
		*b++ = held;
	}
}

/* (a heap's: no depth to mind) */
void qsort(void *list, size_t count, size_t size, int (*compare)(const void *, const void *))
{
	uint8_t *const at = list;

	for (size_t start = count / 2u, end = count; end > 1u;)
	{
		size_t root;

		if (start)
			start--;
		else
			swap(at, at + --end * size, size);
		for (root = start; root * 2u + 1u < end;)
		{
			size_t child = root * 2u + 1u;

			if (child + 1u < end && compare(at + child * size, at + (child + 1u) * size) < 0)
				child++;
			if (compare(at + root * size, at + child * size) >= 0)
				break;
			swap(at + root * size, at + child * size, size);
			root = child;
		}
	}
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

/* ---- text: %s %c %d %u %x %X with a width, 0 and l ---- */

int vsnprintf(char *to, size_t size, const char *format, va_list list)
{
	size_t length = 0;

#define PUT(c) do { if (length + 1u < size) to[length] = (char)(c); length++; } while (0)
	for (; *format; format++)
	{
		char digits[12];
		unsigned width = 0, count = 0, base = 10;
		bool zeros = false, negative = false;
		uint32_t number;

		if (*format != '%')
		{
			PUT(*format);
			continue;
		}
		for (format++; *format == '0'; format++)
			zeros = true;
		for (; *format >= '0' && *format <= '9'; format++)
			width = width * 10u + (unsigned)(*format - '0');
		while (*format == 'l' || *format == 'z')
			format++;
		switch (*format)
		{
		case 's':
			for (const char *text = va_arg(list, const char *); *text; text++)
				PUT(*text);
			continue;
		case 'c':
			PUT(va_arg(list, int));
			continue;
		case 'd': case 'i':
			number = va_arg(list, uint32_t);
			if ((int32_t)number < 0)
				negative = true, number = 0u - number;
			break;
		case 'x': case 'X':
			base = 16;
			__attribute__((fallthrough));
		case 'u':
			number = va_arg(list, uint32_t);
			break;
		default:
			PUT(*format);
			continue;
		}
		do
			digits[count++] = (*format == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[number % base];
		while ((number /= base) != 0u);
		if (negative && zeros)
			PUT('-');
		for (unsigned at = count + negative; at < width; at++)
			PUT(zeros ? '0' : ' ');
		if (negative && !zeros)
			PUT('-');
		while (count)
			PUT(digits[--count]);
	}
	if (size)
		to[length < size ? length : size - 1u] = 0;
#undef PUT
	return (int)length;
}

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

int snprintf(char *to, size_t size, const char *format, ...)
{
	va_list list;
	int length;

	va_start(list, format);
	length = vsnprintf(to, size, format, list);
	va_end(list);
	return length;
}

/* (OPTIONS' numbers for the mouse: never negative) */
long lround(double number)
{
	return (long)(number + 0.5);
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
