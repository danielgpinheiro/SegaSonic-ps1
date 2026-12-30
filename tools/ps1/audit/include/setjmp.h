#pragma once
typedef unsigned long jmp_buf[12];
int setjmp(jmp_buf); void longjmp(jmp_buf, int) __attribute__((noreturn));
