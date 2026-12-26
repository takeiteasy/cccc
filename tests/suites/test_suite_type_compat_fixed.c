// CCCC_FLAGS: --testing
// Where gcc and clang disagree on type compatibility, cccc fixes one answer.
// __builtin_types_compatible_p treats a top-level `_Atomic` and an array
// element's `_Atomic` as significant, as clang does; a function type's own
// return-type cvr qualifiers are dropped; two `aligned(N)` variants meet at
// the plain type; a cast to an aligned typedef keeps `N`. See docs/types.md.

#include <cccc/testing.h>
#include <stdint.h>

typedef _Atomic int ai_t;
typedef volatile int vf_ret_t(void);
typedef int plain_ret_t(void);
typedef _Atomic int af_ret_t(void);
typedef void ap_param_t(_Atomic int);
typedef void plain_param_t(int);
typedef void cp_param_t(const int);
typedef _Atomic int ai_arr_t[3];
typedef int         i_arr_t[3];
typedef int         i64_t __attribute__((aligned(64)));
typedef int         plain_t;

[[cccc::test(return = 42)]]
int test_compat_agreed(void) {
    // arrays
    if (!__builtin_types_compatible_p(int[3], int[3]))
        return 1;
    if (__builtin_types_compatible_p(int[3], int[4]))
        return 2;
    if (!__builtin_types_compatible_p(int[3], int[]))
        return 3;

    // _Atomic below the top level
    if (__builtin_types_compatible_p(_Atomic int *, int *))
        return 4;
    if (__builtin_types_compatible_p(ap_param_t, plain_param_t))
        return 5;

    // cvr below the top level and at a parameter
    if (__builtin_types_compatible_p(const int *, int *))
        return 6;
    if (!__builtin_types_compatible_p(cp_param_t, plain_param_t))
        return 7;

    // top-level cvr
    if (!__builtin_types_compatible_p(const int, int))
        return 8;

    // _Generic: an `_Atomic T:` arm and a plain `T:` arm coexist, and an
    // unqualified control picks the plain one
    _Atomic int ai = 0;
    if (_Generic(ai, ai_t: 1, int: 2, default: 0) != 2)
        return 9;
    if (_Generic((int)0, ai_t: 1, int: 2, default: 0) != 2)
        return 10;

    return 42;
}

[[cccc::test(return = 42)]]
int test_compat_atomic_is_significant(void) {
    if (__builtin_types_compatible_p(_Atomic int, int))
        return 1;
    if (__builtin_types_compatible_p(ai_arr_t, i_arr_t))
        return 2;
    if (!__builtin_types_compatible_p(_Atomic int, ai_t))
        return 3;
    return 42;
}

[[cccc::test(return = 42)]]
int test_compat_function_return(void) {
    // a function type's own return-type cvr is dropped, `_Atomic` is not
    if (!__builtin_types_compatible_p(vf_ret_t, plain_ret_t))
        return 1;
    if (__builtin_types_compatible_p(af_ret_t, plain_ret_t))
        return 2;
    return 42;
}

typedef _Atomic(int *) atomic_ptr_t;
typedef struct { int a; } s_t;
enum e1 { E1 };
enum e2 { E2 };
typedef int      v4i_t __attribute__((vector_size(16)));
typedef unsigned v4u_t __attribute__((vector_size(16)));

[[cccc::test(return = 42)]]
int test_compat_other_pairs(void) {
    int n = 3;
    // clang and gcc disagree on the first two
    if (__builtin_types_compatible_p(atomic_ptr_t, int *))
        return 1;
    if (__builtin_types_compatible_p(_Atomic s_t, s_t))
        return 2;
    if (!__builtin_types_compatible_p(int[n], int[4]))
        return 3;
    if (!__builtin_types_compatible_p(int (*)[], int (*)[3]))
        return 4;
    if (!__builtin_types_compatible_p(const int[3], int[3]))
        return 5;
    if (__builtin_types_compatible_p(enum e1, enum e2))
        return 6;
    if (!__builtin_types_compatible_p(i64_t, int))
        return 7;
    if (__builtin_types_compatible_p(v4i_t, v4u_t))
        return 8;
    if (!__builtin_types_compatible_p(int(int[3]), int(int *)))
        return 9;
    if (__builtin_types_compatible_p(long, long long))
        return 10;
    return 42;
}

[[cccc::test(return = 42)]]
int test_aligned_typedef(void) {
    int x = 0;
    // a cast keeps the typedef's aligned(N)
    if (_Alignof((i64_t)x) != 64)
        return 1;
    if (_Alignof((plain_t)x) != 4)
        return 2;
    // two aligned(N) variants of one type meet at the plain type
    if (_Alignof(x + (i64_t)x) != 4)
        return 3;
    return 42;
}

[[cccc::test(return = 42)]]
int test_signed_char_distinct(void) {
    int8_t i8 = -1;
    if (_Generic((char)0, char: 1, signed char: 2, unsigned char: 3) != 1)
        return 1;
    if (_Generic((signed char)0, char: 1, signed char: 2, unsigned char: 3) != 2)
        return 2;
    if (_Generic((unsigned char)0, char: 1, signed char: 2, unsigned char: 3) != 3)
        return 3;
    if (_Generic(i8, char: 1, signed char: 2, unsigned char: 3) != 2)
        return 4;
    if (__builtin_types_compatible_p(char, signed char))
        return 5;
    if (!__builtin_types_compatible_p(signed char, signed char))
        return 6;
    if ((signed char)0xff != -1)
        return 7;
    return 42;
}

[[cccc::test(return = 42)]]
int test_generic_long_and_long_long_arms(void) {
    long      l  = 0;
    long long ll = 0;
    if (_Generic(l, long: 1, long long: 2) != 1)
        return 1;
    if (_Generic(ll, long: 1, long long: 2) != 2)
        return 2;
    if (_Generic(&ll, long *: 1, long long *: 2) != 2)
        return 3;
    return 42;
}
