// CCCC_VM_SKIP: vector operations run only in a native build
// __builtin_shufflevector and __builtin_convertvector.
typedef int            i4 __attribute__((vector_size(16)));
typedef int            i2 __attribute__((vector_size(8)));
typedef int            i8 __attribute__((vector_size(32)));
typedef float          f4 __attribute__((vector_size(16)));
typedef double         d4 __attribute__((vector_size(32)));
typedef unsigned char  uc4 __attribute__((vector_size(4)));
typedef long           l4 __attribute__((vector_size(32)));

enum { LAST = 7 };

static int calls;
static i4  next(void) { return (i4){++calls, calls, calls, calls}; }

#define CHECK(ok)                                                             \
    do {                                                                      \
        if (!(ok))                                                            \
            return __LINE__;                                                  \
    } while (0)

int main(void) {
    i4 a = {1, 2, 3, 4}, b = {5, 6, 7, 8};
    i4 r = __builtin_shufflevector(a, b, 0, 4, 1, 5);
    CHECK(r[0] == 1 && r[1] == 5 && r[2] == 2 && r[3] == 6);
    i2 low = __builtin_shufflevector(a, a, 0, 1);
    CHECK(low[1] == 2);
    i8 both = __builtin_shufflevector(a, b, 0, 1, 2, 3, 4, 5, 6, LAST);
    CHECK(both[7] == 8);
    CHECK((__builtin_shufflevector(a, b, -1, 3, 2, 7) + 1)[3] == 9);
    r = __builtin_shufflevector(next(), next(), 0, 4, 1, 5);
    CHECK(r[0] == 1 && r[1] == 2);
    r = __builtin_shufflevector(a < 3, a > 3, 0, 1, 6, 7);
    CHECK(r[0] == -1 && r[2] == 0 && r[3] == -1);

    f4 f = __builtin_convertvector(a, f4);
    CHECK(f[3] == 4.0f);
    r = __builtin_convertvector(f * 1.5f, i4);
    CHECK(r[2] == 4);
    d4 d = __builtin_convertvector(f, d4);
    CHECK(d[1] == 2.0);
    uc4 c = __builtin_convertvector(a + 254, uc4);
    CHECK(c[0] == 255 && c[1] == 0);
    l4 l = __builtin_convertvector(-a, l4);
    CHECK(l[0] == -1);
    CHECK(__builtin_convertvector(a + b, f4)[0] == 6.0f);
    return 42;
}
