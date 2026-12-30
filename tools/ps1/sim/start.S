	.set noreorder
	.section .text.start, "ax"
	.globl _start
	.type _start, @function
_start:
	la    $gp, _gp
	jal   main
	nop
	move  $a0, $v0
	li    $v0, 1
	syscall
	nop
	.size _start, . - _start

	.globl sim_call
	.type sim_call, @function
sim_call:
	move  $v0, $a3
	syscall
	jr    $ra
	nop
	.size sim_call, . - sim_call

	.globl exit
	.type exit, @function
exit:
	li    $v0, 1
	syscall
	nop
	.size exit, . - exit

/* int setjmp(jmp_buf), void longjmp(jmp_buf, int): the registers a function keeps */
	.globl setjmp
	.type setjmp, @function
setjmp:
	sw    $s0, 0($a0)
	sw    $s1, 4($a0)
	sw    $s2, 8($a0)
	sw    $s3, 12($a0)
	sw    $s4, 16($a0)
	sw    $s5, 20($a0)
	sw    $s6, 24($a0)
	sw    $s7, 28($a0)
	sw    $fp, 32($a0)
	sw    $sp, 36($a0)
	sw    $ra, 40($a0)
	jr    $ra
	move  $v0, $zero
	.size setjmp, . - setjmp

	.globl longjmp
	.type longjmp, @function
longjmp:
	lw    $s0, 0($a0)
	lw    $s1, 4($a0)
	lw    $s2, 8($a0)
	lw    $s3, 12($a0)
	lw    $s4, 16($a0)
	lw    $s5, 20($a0)
	lw    $s6, 24($a0)
	lw    $s7, 28($a0)
	lw    $fp, 32($a0)
	lw    $sp, 36($a0)
	lw    $ra, 40($a0)
	bnez  $a1, 1f
	move  $v0, $a1
	li    $v0, 1
1:	jr    $ra
	nop
	.size longjmp, . - longjmp
