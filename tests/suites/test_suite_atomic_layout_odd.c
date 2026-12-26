// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: clang and gcc lay these out differently; tests/smoke/layout_guards_host_cc.sh builds them
#include <cccc/testing.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>

typedef struct { char c[3]; } S3;
typedef struct { char c[5]; } S5;
typedef struct { int a, b, c; } I3;
typedef struct {} None;

#ifdef __APPLE__
#define IS(T, plain, padded)                                                   \
    _Static_assert(sizeof(_Atomic T) == (padded));                             \
    _Static_assert(_Alignof(_Atomic T) == (padded));                           \
    _Static_assert(sizeof(typeof_unqual(_Atomic T)) == (plain))
#else
#define IS(T, plain, padded)                                                   \
    _Static_assert(sizeof(_Atomic T) == (plain));                              \
    _Static_assert(_Alignof(_Atomic T) == _Alignof(T))
#endif
IS(S3, 3, 4);
IS(S5, 5, 8);
IS(I3, 12, 16);
IS(None, 0, 1);

struct Late;
typedef _Atomic struct Late ALate;
struct Late { char c[3]; };
_Static_assert(sizeof(ALate) == sizeof(_Atomic S3));

_Atomic S3 g_odd = {{1, 2, 3}};
struct { char c; _Atomic S3 m; char d; } g_outer = {1, {{4, 5, 6}}, 7};

static S3 by_value(_Atomic S3 p) { return p; }
static S3 from_global(void) { return g_odd; }

#pragma cccc suite begin "atomic layout, odd sizes"

[[cccc::test(return = 42)]]
int globals(void) {
    S3 v = g_odd, m = g_outer.m;
    return v.c[2] == 3 && m.c[0] == 4 && m.c[2] == 6 && g_outer.d == 7 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int load_and_store(void) {
    _Atomic S3 t;
    S3 v = {{1, 2, 3}};
    atomic_store(&t, v);
    S3 r = atomic_load(&t);
    v = (t = r);
    return r.c[2] == 3 && v.c[1] == 2 ? 42 : 1;
}

// The value ends where the heap block does.
[[cccc::test(return = 42, flags = "-3")]]
int copies_read_only_the_value(void) {
    S3 *h = malloc(sizeof *h);
    *h = (S3){{7, 8, 9}};
    _Atomic S3 *p = malloc(sizeof *p);
    *p = *h;
    S3 a = *p;
    atomic_store(p, *h);
    S3 b = by_value(*h);
    free(p);
    free(h);
    return a.c[2] == 9 && b.c[0] == 7 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int array_elements(void) {
    _Atomic S3 t[3];
    S3 v = {{1, 2, 3}};
    for (int i = 0; i < 3; i++) {
        v.c[0] = i;
        t[i] = v;
    }
    S3 mid = t[1], end = t[2];
    return mid.c[0] == 1 && mid.c[2] == 3 && end.c[0] == 2 &&
                   from_global().c[1] == 2
               ? 42
               : 1;
}

// Only the value is exchanged and compared, not the padding after it.
[[cccc::test(return = 42)]]
int exchange(void) {
    _Atomic S3 t;
    atomic_init(&t, ((S3){{1, 2, 3}}));
    struct { S3 seen; char after[5]; } e = {{{9, 9, 9}}, {4, 4, 4, 4, 4}};
    S3 old = atomic_exchange(&t, ((S3){{4, 5, 6}}));
    if (old.c[0] != 1 || old.c[2] != 3)
        return 1;
    if (atomic_compare_exchange_strong(&t, &e.seen, old) || e.seen.c[2] != 6)
        return 2;
    if (!atomic_compare_exchange_strong(&t, &e.seen, old))
        return 3;
    for (int i = 0; i < 5; i++)
        if (e.after[i] != 4)
            return 4;
    _Atomic I3 w;
    atomic_init(&w, ((I3){1, 2, 3}));
    I3 was = atomic_exchange(&w, ((I3){4, 5, 6})), seen = {4, 5, 6};
    if (was.c != 3 || !atomic_compare_exchange_strong(&w, &seen, was))
        return 5;
    I3 now = w;
    return now.a == 1 && now.c == 3 ? 42 : 6;
}

#pragma cccc suite end
