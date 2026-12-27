// CCCC_VM_SKIP: vector arithmetic runs only in a native build
// CCCC_FLAGS: -w
// Every operator on every element type and width gives what the same operator
// gives element by element.
#include <stdio.h>

static int bad;

#define EACH(ok)                                                              \
    do {                                                                      \
        for (int i = 0; i < n; i++)                                           \
            if (!(ok)) {                                                      \
                printf("line %d, element %d: %s\n", __LINE__, i, #ok);        \
                bad++;                                                        \
                break;                                                        \
            }                                                                 \
    } while (0)

#define BINARY(T, op)                                                         \
    r = a op b;                                                               \
    EACH(r[i] == (T)(a[i] op b[i]));                                          \
    r = a op k;                                                               \
    EACH(r[i] == (T)(a[i] op k));                                             \
    r = a op 2;                                                               \
    EACH(r[i] == (T)(a[i] op 2));                                             \
    r = a;                                                                    \
    r op## = b;                                                               \
    EACH(r[i] == (T)(a[i] op b[i]));

#define REVERSED(T, op)                                                       \
    r = 100 op b;                                                             \
    EACH(r[i] == (T)(100 op b[i]));

#define COMPARE(T, op)                                                        \
    m = a op b;                                                               \
    EACH(m[i] == -(a[i] op b[i]));                                            \
    m = a op 5;                                                               \
    EACH(m[i] == -(a[i] op 5));

#define COMMON(T, MASK, bytes)                                                \
    typedef T    vec __attribute__((vector_size(bytes)));                     \
    typedef MASK mask __attribute__((vector_size(bytes)));                    \
    int          n = bytes / sizeof(T);                                       \
    vec          a, b, r;                                                     \
    mask         m;                                                           \
    T            k = 3;                                                       \
    for (int i = 0; i < n; i++) {                                             \
        a[i] = (T)(i * 7 % 23 + 1);                                           \
        b[i] = (T)(i % 5 + 1);                                                \
    }                                                                         \
    BINARY(T, +) BINARY(T, -) BINARY(T, *) BINARY(T, /)                       \
    REVERSED(T, +) REVERSED(T, -) REVERSED(T, *) REVERSED(T, /)               \
    COMPARE(T, ==) COMPARE(T, !=) COMPARE(T, <) COMPARE(T, <=)                \
    COMPARE(T, >) COMPARE(T, >=)                                              \
    r = -a;                                                                   \
    EACH(r[i] == (T)-a[i]);                                                   \
    r = +a;                                                                   \
    vec old = r++;                                                            \
    EACH(r[i] == (T)(a[i] + 1) && old[i] == a[i]);                            \
    old = --r;                                                                \
    EACH(r[i] == a[i] && old[i] == a[i]);

#define FLOATING(name, T, MASK, bytes)                                        \
    static void name(void) { COMMON(T, MASK, bytes) }

#define INTEGER(name, T, MASK, bytes)                                         \
    static void name(void) {                                                  \
        COMMON(T, MASK, bytes)                                                \
        BINARY(T, %) BINARY(T, &) BINARY(T, |) BINARY(T, ^)                   \
        BINARY(T, <<) BINARY(T, >>)                                           \
        REVERSED(T, %) REVERSED(T, &) REVERSED(T, |) REVERSED(T, ^)           \
        r = ~a;                                                               \
        EACH(r[i] == (T)~a[i]);                                               \
    }

#define WIDTHS(KIND, name, T, MASK)                                           \
    KIND(name##_16, T, MASK, 16)                                              \
    KIND(name##_32, T, MASK, 32)

#define TYPES(X)                                                              \
    X(INTEGER, plain_char, char, signed char)                                 \
    X(INTEGER, schar, signed char, signed char)                               \
    X(INTEGER, uchar, unsigned char, signed char)                             \
    X(INTEGER, sshort, short, short)                                          \
    X(INTEGER, ushort, unsigned short, short)                                 \
    X(INTEGER, sint, int, int)                                                \
    X(INTEGER, uint, unsigned, int)                                           \
    X(INTEGER, slong, long, long)                                             \
    X(INTEGER, ulong, unsigned long, long)                                    \
    X(INTEGER, llong, long long, long)                                        \
    X(INTEGER, int128, __int128, __int128)                                    \
    X(INTEGER, uint128, unsigned __int128, __int128)                          \
    X(FLOATING, f16, _Float16, short)                                         \
    X(FLOATING, f32, float, int)                                              \
    X(FLOATING, f64, double, long)

TYPES(WIDTHS)
INTEGER(schar_8, signed char, signed char, 8)
INTEGER(ushort_8, unsigned short, short, 8)
INTEGER(sint_8, int, int, 8)
FLOATING(f32_8, float, int, 8)
INTEGER(slong_8, long, long, 8)

int main(void) {
#define RUN(KIND, name, T, MASK) name##_16(), name##_32();
    TYPES(RUN)
    schar_8(), ushort_8(), sint_8(), f32_8(), slong_8();
    return bad ? 1 : 42;
}
