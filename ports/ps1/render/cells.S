/*
 *    cells.S: cells.h on the R3000A
 *
 *    license:BSD-3-Clause
 *    A drawn cell is about 45 cycles, an empty one 20: a load from the RAM waits 5 to 6, so all but the cell, its place and its
 *    palette stays in registers. 'blocks' and 'run' are in the scratchpad (fast.h).
 */
#include "cells.h"
#include "tiles.h"

	.set noreorder
	.set noat
	.text

#define run      $a0
#define blocks   $a1
#define at_      $a2
#define last     $a3
#define colours  $t0
#define shift    $t1
#define mask     $t2
#define to       $t3
#define head     $t4
#define room     $t5
#define page     $t6
#define rect     $t7
#define x        $t8
#define y        $t9
#define down     $s0
#define fourth   $s1
#define hidden   $s2
#define bit      $s3
#define whole    $s4
#define cell     $v0
#define place    $v1
#define palette  $s5
#define some     $s6
#define more     $at

/* the loop, for rectangles of 'words' words; 'looks': what is hidden is looked at */
.macro loop words looks
	b	2f
	nop
1:	/* the next cell */
.if \looks
	sll	bit, bit, 1
.endif
	addiu	x, x, 16
2:	beq	at_, last, done
	nop
	lhu	cell, 0(at_)
	addiu	at_, at_, 2
	srl	some, cell, 4
	andi	some, some, 0x1FC
	addu	some, some, blocks
	lw	some, 0(some)
	andi	more, cell, 63
	sll	more, more, 1
	addu	some, some, more
	lhu	place, 0(some)
.if \looks
	and	more, hidden, bit
	bnez	more, 1b
.endif
	srlv	palette, cell, shift
	beqz	place, 1b
	and	palette, palette, mask
	addu	palette, palette, colours
	lhu	palette, 0(palette)
	sltiu	more, place, 2
	beqz	palette, other
	nop
	bnez	more, other
	srl	some, cell, 14
.if \looks
	andi	more, place, TILE_WHOLE
	beqz	more, 3f
	nop
	or	whole, whole, bit
3:
.endif
	bnez	some, 7f
	sltiu	more, room, 5
9:	beqz	more, 4f
	andi	some, place, 15
	/* the packet is full, or there is none */
	beqz	head, 5f
	li	more, CELL_PACKET
	subu	more, more, room
	sll	more, more, 24
	sll	cell, to, 8
	srl	cell, cell, 8
	or	more, more, cell
	sw	more, 0(head)
5:	move	head, to
	addiu	to, to, 4
	li	room, CELL_PACKET
4:	beq	some, page, 6f
	andi	place, place, TILE_TEXEL
	/* its page: 0xE1000200 | 16 | 15 - some */
	move	page, some
	lui	more, 0xE100
	ori	more, more, 0x021F
	subu	more, more, some
	sw	more, 0(to)
	addiu	to, to, 4
	addiu	room, room, -1
6:	addu	place, place, down
	sll	palette, palette, 16
	or	place, place, palette
	andi	some, x, 0xFFFF
	or	some, some, y
	sw	rect, 0(to)
	sw	some, 4(to)
	sw	place, 8(to)
.if \words == 4
	sw	fourth, 12(to)
.endif
	addiu	to, to, 4 * \words
	b	1b
	addiu	room, room, -\words
7:	/* mirrored: another tile, or noted */
	srl	more, place, TILE_TURN_AT
	andi	more, more, 3
	bne	more, some, 8f
	nop
	addiu	place, place, 0x10
	b	9b
	sltiu	more, room, 5
8:	lw	some, CELL_TURNED(run)
	andi	more, x, 0xFFFF
	sll	palette, palette, 16
	or	palette, palette, more
	sll	cell, cell, 16
	or	cell, cell, place
	sw	palette, 0(some)
	sw	cell, 4(some)
	addiu	some, some, 8
	b	1b
	sw	some, CELL_TURNED(run)
.endm

	.globl	cells_run
	.type	cells_run, @function
	.ent	cells_run
cells_run:
	sw	$s0, CELL_KEPT + 0(run)
	sw	$s1, CELL_KEPT + 4(run)
	sw	$s2, CELL_KEPT + 8(run)
	sw	$s3, CELL_KEPT + 12(run)
	sw	$s4, CELL_KEPT + 16(run)
	sw	$s5, CELL_KEPT + 20(run)
	sw	$s6, CELL_KEPT + 24(run)
	lw	at_, CELL_AT(run)
	lw	last, CELL_END(run)
	lw	colours, CELL_COLOURS(run)
	lw	shift, CELL_SHIFT(run)
	lw	mask, CELL_MASK(run)
	lw	to, CELL_TO(run)
	lw	head, CELL_HEAD(run)
	lw	room, CELL_ROOM(run)
	lw	page, CELL_PAGE(run)
	lw	rect, CELL_RECT(run)
	lw	x, CELL_X(run)
	lw	y, CELL_Y(run)
	lw	down, CELL_DOWN(run)
	lw	fourth, CELL_SIZE(run)
	lw	hidden, CELL_HIDDEN(run)
	lw	bit, CELL_BIT(run)
	lw	whole, CELL_WHOLE(run)
	bnez	fourth, cut
	nop
	bnez	bit, looking
	nop
	loop 3 0
looking:
	loop 3 1
cut:
	bnez	bit, cut_looking
	nop
	loop 4 0
cut_looking:
	loop 4 1

other:	/* the caller's, which goes on after it */
	addiu	at_, at_, -2
	b	out
	li	$v0, 1
done:
	li	$v0, 0
out:
	sw	at_, CELL_AT(run)
	sw	to, CELL_TO(run)
	sw	head, CELL_HEAD(run)
	sw	room, CELL_ROOM(run)
	sw	page, CELL_PAGE(run)
	sw	x, CELL_X(run)
	sw	bit, CELL_BIT(run)
	sw	whole, CELL_WHOLE(run)
	lw	$s0, CELL_KEPT + 0(run)
	lw	$s1, CELL_KEPT + 4(run)
	lw	$s2, CELL_KEPT + 8(run)
	lw	$s3, CELL_KEPT + 12(run)
	lw	$s4, CELL_KEPT + 16(run)
	lw	$s5, CELL_KEPT + 20(run)
	lw	$s6, CELL_KEPT + 24(run)
	jr	$ra
	nop
	.end	cells_run
	.size	cells_run, . - cells_run
