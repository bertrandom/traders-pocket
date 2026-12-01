#ifndef _POCKET_SETJMP_H
#define _POCKET_SETJMP_H
/* ra, sp, gp, tp, s0-s11 (crt0.S's setjmp/longjmp) */
typedef unsigned long jmp_buf[16];
int  setjmp(jmp_buf env) __attribute__((returns_twice));
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
#endif
