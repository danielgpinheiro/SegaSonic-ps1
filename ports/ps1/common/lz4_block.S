/*
 *    lz4_block.S: lz4_block.h on the R3000A, a word at a time
 *
 *    license:BSD-3-Clause
 *    A load waits 5 to 6 cycles for the RAM whatever its size, so a byte loop is about 14 cycles a byte (lz4_block.c); this is about 2 to 5.
 *    A copy may write up to 3 bytes over its end: what comes next in the block writes there again. A block ends with 5 bytes or more
 *    that are given and not copied (the format's own rule), and the last given ones are written to the byte.
 */
	.set noreorder
	.set noat
	.text

#define from   $a0
#define to     $a2
#define limit  $t0
#define token  $t1
#define length $t2
#define stop   $t3
#define source $t4
#define word   $t5
#define byte   $t6
#define start  $v1
#define back   $t7
#define most   $t8    /* 15 */
#define full   $t9    /* 255 */

/* source to 'to' until 'stop': 4 bytes at a time from anywhere to anywhere. 'after' is the last delay slot's */
.macro copy_any label
\label:
	lwr    word, 0(source)
	lwl    word, 3(source)
	addiu  to, to, 4
	swr    word, -4(to)
	swl    word, -1(to)
	sltu   $at, to, stop
	bnez   $at, \label
	addiu  source, source, 4
.endm

/* a long copy: the place written is brought to a word first; the words read may be anywhere, or, more often, are whole ones too */
.macro copy_long name
	lwr    word, 0(source)
	lwl    word, 3(source)
	andi   $at, to, 3
	swr    word, 0(to)
	swl    word, 3(to)
	subu   $at, $a3, $at          /* 4 - it */
	addu   to, to, $at
	addu   source, source, $at
	andi   $at, source, 3
	bnez   $at, 3f
	addiu  $at, to, 15
	/* whole words */
	sltu   $at, $at, stop
	beqz   $at, 2f
	addiu  back, stop, -15
1:	lw     word, 0(source)
	addiu  to, to, 16
	sw     word, -16(to)
	lw     word, 4(source)
	nop
	sw     word, -12(to)
	lw     word, 8(source)
	nop
	sw     word, -8(to)
	lw     word, 12(source)
	sltu   $at, to, back
	sw     word, -4(to)
	bnez   $at, 1b
	addiu  source, source, 16
2:	sltu   $at, to, stop
	beqz   $at, 5f
	nop
	lw     word, 0(source)
	addiu  source, source, 4
	sw     word, 0(to)
	b      2b
	addiu  to, to, 4
	/* from between words */
3:	lwr    word, 0(source)
	lwl    word, 3(source)
	addiu  to, to, 4
	sw     word, -4(to)
	sltu   $at, to, stop
	bnez   $at, 3b
	addiu  source, source, 4
5:
.endm

	.globl lz4_block_unpack
	.ent   lz4_block_unpack
lz4_block_unpack:
	addu   limit, from, $a1
	move   start, to
	li     $a3, 4
	li     most, 15
	li     full, 255

next:
	lbu    token, 0(from)
	addiu  from, from, 1
	srl    length, token, 4
	beqz   length, match
	andi   token, token, 15
	beq    length, most, given_more
	nop
given:
	addu   source, from, $0
	addu   from, from, length
	sltu   $at, from, limit
	beqz   $at, last
	addu   stop, to, length
	sltiu  $at, length, 24
	beqz   $at, given_long
	nop
	copy_any given_any
	move   to, stop

match:
	lbu    word, 0(from)
	lbu    byte, 1(from)
	addiu  from, from, 2
	sll    byte, byte, 8
	or     back, word, byte
	subu   source, to, back
	beq    token, most, match_more
	addiu  length, token, 4
matched:
	sltiu  $at, back, 4
	bnez   $at, near
	addu   stop, to, length
	sltiu  $at, length, 24
	beqz   $at, match_long
	nop
	copy_any match_any
	b      next
	move   to, stop

given_more:
	lbu    word, 0(from)
	addiu  from, from, 1
	beq    word, full, given_more
	addu   length, length, word
	b      given
	nop

match_more:
	lbu    word, 0(from)
	addiu  from, from, 1
	beq    word, full, match_more
	addu   length, length, word
	b      matched
	nop

given_long:
	copy_long
	b      match
	move   to, stop

match_long:
	copy_long
	b      next
	move   to, stop

/* the same 1, 2 or 3 bytes again and again */
near:
	lbu    word, 0(source)
	lbu    byte, 1(source)
	li     $at, 3
	beq    back, $at, three
	li     $at, 1
	bne    back, $at, two
	sll    $at, word, 8
	/* one: the usual empty stretch. (its byte is all there is to read, not the one after) */
	or     word, word, $at
	sll    $at, word, 16
	or     word, word, $at
	swr    word, 0(to)
	swl    word, 3(to)
	andi   $at, to, 3
	subu   $at, $a3, $at
	addu   to, to, $at
	addiu  $at, to, 15
	sltu   $at, $at, stop
	beqz   $at, 2f
	addiu  back, stop, -15
1:	addiu  to, to, 16
	sw     word, -16(to)
	sw     word, -12(to)
	sltu   $at, to, back
	sw     word, -8(to)
	bnez   $at, 1b
	sw     word, -4(to)
2:	sltu   $at, to, stop
	beqz   $at, 3f
	addiu  to, to, 4
	b      2b
	sw     word, -4(to)
3:	b      next
	move   to, stop

two:
	sll    byte, byte, 8
	or     word, word, byte
	sll    $at, word, 16
	or     word, word, $at
1:	addiu  to, to, 4
	swr    word, -4(to)
	sltu   $at, to, stop
	bnez   $at, 1b
	swl    word, -1(to)
	b      next
	move   to, stop

three:
	lbu    word, 0(source)
	addiu  source, source, 1
	addiu  to, to, 1
	bne    to, stop, three
	sb     word, -1(to)
	b      next
	nop

/* the last given bytes: none too many */
last:
	addiu  $at, to, 4
	sltu   $at, stop, $at
	bnez   $at, 2f
	nop
	lwr    word, 0(source)
	lwl    word, 3(source)
	addiu  to, to, 4
	swr    word, -4(to)
	swl    word, -1(to)
	b      last
	addiu  source, source, 4
2:	beq    to, stop, 3f
	nop
	lbu    word, 0(source)
	addiu  source, source, 1
	addiu  to, to, 1
	b      2b
	sb     word, -1(to)
3:	jr     $ra
	subu   $v0, stop, start
	.end   lz4_block_unpack
