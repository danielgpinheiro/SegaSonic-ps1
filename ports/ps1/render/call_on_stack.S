/*
 * ps1_call_on_stack(function, top): calls it with its stack from 'top' down (the drawing of the sprites, in the fast memory; platform/sound.cpp, from an interrupt)
 */
    .set noreorder
    .text
    .globl ps1_call_on_stack
    .type ps1_call_on_stack, @function
ps1_call_on_stack:
    addiu $a1, $a1, -24
    sw $ra, 20($a1)
    sw $sp, 16($a1)
    jalr $a0
    move $sp, $a1
    lw $ra, 20($sp)
    lw $sp, 16($sp)
    jr $ra
    nop
    .size ps1_call_on_stack, .-ps1_call_on_stack
