/*
 *    fast.h: the CPU's fast memory (the scratchpad, 1 KB: a load waits for nothing, the RAM's 5 cycles), as render.c divides it
 *
 *    license:BSD-3-Clause
 *    While the planes are drawn: the current bank's 128 blocks of tiles' places, the mirrored cells of a row, struct plane_draw.
 *    While the sprites are: all of it is the stack. What a sprite may call for the files goes back to the program's stack
 *    (fast_stack_leave), as nobody knows how deep that is; the rest needs 700 bytes at most.
 */
#ifndef PS1_RENDER_FAST_H
#define PS1_RENDER_FAST_H

#ifdef __mips__
#define FAST_MEMORY     0x1F800000u
#define FAST_AT_TURNED  0x200u
#define FAST_AT_DRAW    0x300u
#define FAST_BYTES      0x400u

void ps1_call_on_stack(void (*function)(void), void *top);    /* call_on_stack.S */
extern void *fast_stack_left;                                 /* the program's, while the fast one is used */

static inline void fast_stack_call(void (*function)(void))
{
	void *here;

	__asm__ volatile("move %0, $sp" : "=r"(here));
	fast_stack_left = here;
	ps1_call_on_stack(function, (void *)(FAST_MEMORY + FAST_BYTES));
	fast_stack_left = 0;
}

static inline void fast_stack_leave(void (*function)(void))
{
	void *const left = fast_stack_left;

	if (!left)
	{
		function();
		return;
	}
	fast_stack_left = 0;
	ps1_call_on_stack(function, left);
	fast_stack_left = left;
}
#else
#define fast_stack_call(function)  function()
#define fast_stack_leave(function) function()
#endif

#endif
