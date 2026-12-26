// CCCC_NATIVE_SKIP: negative tests are VM-only
#include <cccc/testing.h>

typedef struct { int a, b; } Pair;
typedef union { int a; float f; } Num;
struct Item { _Atomic Pair m; int k; };

#pragma cccc suite begin "atomic_members"

[[cccc::test(error = "member of an _Atomic struct cannot be accessed")]]
void store(void) { _Atomic Pair l; l.a = 1; }

[[cccc::test(error = "member of an _Atomic struct cannot be accessed")]]
int load(void) { _Atomic Pair *p = 0; return p->a; }

[[cccc::test(error = "member of an _Atomic union cannot be accessed")]]
void increment(void) { _Atomic Num *p = 0; p->a++; }

[[cccc::test(error = "member of an _Atomic struct cannot be accessed")]]
int *address(void) { struct Item *i = 0; return (int *)&i->m.b; }

[[cccc::test(error = "member of an _Atomic struct cannot be accessed")]]
int element(void) { _Atomic Pair *p = 0; return p[1].b; }

[[cccc::test(error = "member of an _Atomic struct cannot be accessed")]]
unsigned long offset(void) { return __builtin_offsetof(_Atomic Pair, b); }

[[cccc::test(return = 42)]]
int unevaluated_and_enclosing(void) {
    struct Item i = {{4, 2}, 1};
    _Atomic Pair *p = &i.m;
    typeof(p->a) a = 0;
    Pair v = i.m;
    Assert(sizeof p->a == sizeof(int) && i.k == 1 && a == 0);
    Assert(__builtin_offsetof(struct Item, m) == 0);
    return v.a * 10 + v.b;
}

#pragma cccc suite end
