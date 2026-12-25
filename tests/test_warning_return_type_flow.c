// CCCC_FLAGS: -Wreturn-type
// CCCC_REJECT_STDERR: warning
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
enum E { A, B };
typedef struct { int a; } S;
jmp_buf jb;
__attribute__((noreturn)) void die(void) { exit(1); }

int call(int c) { if (c) return 1; die(); }
int both_arms(int c) { if (c) return 1; else die(); }
int in_comma(void) { (void)0, die(); }
int in_conditional(int c) { c ? die() : abort(); }
int in_initializer(void) { int x = (die(), 1); }
int in_stmt_expr(void) { ({ die(); }); }
int in_condition(void) { do { } while ((die(), 0)); }
int before_the_end(int c) { die(); c++; }
int pointer(void) { void (*p)(void) __attribute__((noreturn)) = die; p(); }
int jumps(void) { longjmp(jb, 1); }
int asserts(void) { assert(0); }
int unreachable_end(void) { __builtin_unreachable(); }
int traps(void) { __builtin_trap(); }
S aggregate(void) { die(); }

int endless_while(void) { while (1) { } }
int endless_for(int c) { for (;;) { if (c) return 1; } }
int inner_break(int c) { for (;;) switch (c) { case 1: break; } }
int do_once(void) { do { return 1; } while (0); }
int constant_if(void) { if (sizeof(int) == 4) return 1; }
int constant_switch(void) { switch (3) { case 3: return 1; } }

int with_default(int c) { switch (c) { case 1: return 1; default: die(); } }
int all_named(enum E e) { switch (e) { case A: return 1; case B: return 2; } }
int named_by_range(enum E e) { switch (e) { case A ... B: return 1; } }

int backward(void) { x: goto x; }
int crossing(void) { goto a; b: return 1; a: goto b; }
int unused_label(void) { return 1; x: ; }
int computed(int c) {
    static void *t[] = {&&a, &&b};
    goto *t[c];
a:  return 1;
b:  return 2;
}

_Noreturn void never(int c) { for (;;) c++; }
_Noreturn int never_int(void) { die(); }

int main(void) { return 42; }
