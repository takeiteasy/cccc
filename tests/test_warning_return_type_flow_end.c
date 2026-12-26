// CCCC_FLAGS: -Wreturn-type -Wno-div-by-zero
// CCCC_EXPECT_STDERR: 23 warnings generated
// CCCC_EXPECT_STDERR: function declared 'noreturn' can return
#include <stdlib.h>
enum E { A, B };
typedef struct { int a; } S;

int one_arm(int c) { if (c) exit(1); }
int right_operand(int c) { c && (exit(1), 1); }
int leaves_loop(int c) { for (;;) if (c) break; }
int leaves_do(int c) { do { if (c) break; } while (1); }
int continues_do(int c) { do { if (c) continue; return 1; } while (0); }
int condition(int c) { while (c) return 1; }
int never_entered(void) { for (; 0;) return 1; }
int no_default(int c) { switch (c) { case 1: return 1; } }
int leaves_switch(int c) { switch (c) { case 1: return 1; default: break; } }
int constant_switch(void) { switch (3) { case 2: return 1; } }
int not_all_named(enum E e) { switch (e) { case A: return 1; } }
int named_but_leaves(enum E e) { switch (e) { case A: return 1; case B: break; } }
int backward(int c) { x: if (c) goto x; }
int loops_back(int c) { goto in; for (;;) { if (c) break; in: c++; } }
int do_loops_back(int c) { goto in; do { if (c) break; in: c++; } while (1); }
int case_in_loop(int c) {
    switch (c) { default: return 1; while (1) { if (c > 9) break; case 1: c++; } }
}
int no_value(void) { if (1 / 0) return 1; }
int into_dead_code(void) { if (0) x: return 1; }
int computed(int c) {
    static void *t[] = {&&a, &&b};
    goto *t[c];
a:  return 1;
b:  ;
}
int asm_label(void) { asm goto("" : : : : out); return 1; out: ; }
int plain_asm(void) { asm(""); }
S aggregate(int c) { if (c) return (S){1}; }
_Noreturn void returns(int c) { while (c) c--; }

int main(void) { return 42; }
