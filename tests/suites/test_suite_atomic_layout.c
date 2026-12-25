// CCCC_FLAGS: --testing
#include <cccc/testing.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdlib.h>

typedef struct { char c[2]; } S2;
typedef struct { int a, b; } I2;
typedef struct { long a, b; } L2;
typedef struct { long v[3]; } L3;
typedef union { int i; char c[8]; } U8;
typedef _Complex float CF;
typedef _Complex double CD;
typedef long Low __attribute__((aligned(4)));

// size and alignment of an _Atomic object
#define IS(T, size, align)                                                     \
    _Static_assert(sizeof(_Atomic T) == (size));                               \
    _Static_assert(_Alignof(_Atomic T) == (align));                            \
    _Static_assert(sizeof(_Atomic(T)) == (size));                              \
    _Static_assert(offsetof(struct { char c; const _Atomic T m; }, m) == (align))
IS(S2, 2, 2);
IS(I2, 8, 8);
IS(L2, 16, 16);
IS(L3, 24, 8);
IS(U8, 8, 8);
IS(CF, 8, 8);
IS(CD, 16, 16);
IS(Low, 8, 8);
IS(int, 4, 4);

// Taking _Atomic off again gives the plain layout.
_Atomic I2 g_pair = {1, 2};
_Static_assert(_Alignof(typeof_unqual(g_pair)) == 4);
_Static_assert(_Alignof(typeof(((void)0, g_pair))) == 4);
_Static_assert(_Generic(g_pair, I2: 1, default: 0));

struct Packed { char c; _Atomic I2 m; } __attribute__((packed));
_Static_assert(offsetof(struct Packed, m) == 1);

// Completed only after _Atomic was applied.
struct Late;
extern const _Atomic struct Late *g_late;
typedef _Atomic struct Late ALate;
struct Late { short a, b; };
_Static_assert(_Alignof(ALate) == 4);
_Static_assert(_Alignof(typeof(*g_late)) == 4);

struct Outer { char c; _Atomic I2 m; char d; };
struct Outer g_outer = {1, {3, 4}, 5};
_Atomic L2 g_array[2] = {{1, 2}, {3, 4}};

static I2 by_value(_Atomic I2 p) {
    I2 v = p;
    v.b++;
    return v;
}
static L2 from_global(void) { return g_array[1]; }

#pragma cccc suite begin "atomic layout"

[[cccc::test(return = 42)]]
int globals(void) {
    I2 v = g_pair, m = g_outer.m;
    L2 e = g_array[1];
    return v.b == 2 && m.a == 3 && m.b == 4 && g_outer.d == 5 && e.b == 4 ? 42
                                                                          : 1;
}

[[cccc::test(return = 42)]]
int locals_are_aligned(void) {
    char pad = 1;
    _Atomic L2 l;
    struct { char c; _Atomic I2 m[2]; } s;
    L2 v = {5, 6};
    I2 w = {7, 8};
    l = v;
    s.m[1] = w;
    v = l;
    w = s.m[1];
    return pad && (size_t)&l % 16 == 0 && (size_t)&s.m[1] % 8 == 0 &&
                   sizeof s == 24 && v.b == 6 && w.a == 7
               ? 42
               : 1;
}

[[cccc::test(return = 42)]]
int parameters_and_results(void) {
    I2 v = by_value((I2){1, 2});
    return v.a == 1 && v.b == 3 && from_global().a == 3 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int heap(void) {
    _Atomic I2 *p = malloc(3 * sizeof *p);
    I2 v = {8, 9};
    atomic_store(&p[2], v);
    I2 r = atomic_load(&p[2]);
    size_t stride = (char *)(p + 1) - (char *)p;
    free(p);
    return r.a == 8 && r.b == 9 && stride == 8 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int complex_values(void) {
    struct { char c; _Atomic CD d; } s;
    CD v = 2.5;
    s.d = v;
    CD r = s.d;
    return (double)r == 2.5 && sizeof s == 32 ? 42 : 1;
}

typedef int Num;
typedef int *Ptr;
typedef struct { _Atomic Num n; char c; } Counter;
_Atomic Ptr g_ptr;

static int bump(_Atomic Num n, _Atomic Ptr p) {
    n += 2;
    *p = n;
    return n;
}

[[cccc::test(return = 42)]]
int through_a_typedef(void) {
    Counter k = {1, 2};
    int v = 0;
    k.n += 5;
    ++k.n;
    g_ptr = &v;
    int r = bump(k.n, g_ptr);
    return r == 9 && v == 9 && *g_ptr == 9 ? 42 : 1;
}

#pragma cccc suite end
