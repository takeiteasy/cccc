// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

// Suite: what a vector_size type refuses.

#include <cccc/testing.h>
typedef float xmm __attribute__((vector_size(16)));
typedef float ymm __attribute__((vector_size(32)));
typedef int   xi __attribute__((vector_size(16)));
typedef int   xi2 __attribute__((vector_size(8)));
typedef unsigned    xu __attribute__((vector_size(16)));
typedef short       xs __attribute__((vector_size(16)));
typedef char        xc __attribute__((vector_size(16)));
typedef signed char xsc __attribute__((vector_size(16)));
typedef long        xl __attribute__((vector_size(16)));
typedef long long   xll __attribute__((vector_size(16)));

[[cccc::test(error = "a vector does not convert to a pointer")]]
void test_no_pointer_conversion(void) {
    xmm a;
    float *p = a;
}

[[cccc::test(error = "a vector does not convert to a pointer")]]
void test_no_dereference(void) {
    xmm a;
    float f = *a;
}

[[cccc::test(error = "a vector does not convert to a pointer")]]
void test_no_reversed_subscript(void) {
    xmm a;
    float f = 2[a];
}

[[cccc::test(error = "a vector does not convert to a pointer")]]
void test_no_argument(void) {
    void sink(float *); xmm a;
    sink(a);
}

[[cccc::test(error = "invalid operands to")]]
void test_no_pointer_arithmetic(void) {
    xi a; int *p;
    a + p;
}

[[cccc::test(error = "; cast one to the other's type")]]
void test_no_other_element_type(void) {
    xi a; xmm b;
    a + b;
}

[[cccc::test(error = "invalid operands to")]]
void test_no_other_element_count(void) {
    xi a; xi2 b;
    a + b;
}

[[cccc::test(error = "invalid operands to")]]
void test_no_other_width_shift(void) {
    xi a; xi2 b;
    a << b;
}

[[cccc::test(error = "invalid operands to")]]
void test_no_compare_other_type(void) {
    xi a; xmm b;
    a == b;
}

[[cccc::test(error = "invalid operands to %")]]
void test_no_float_remainder(void) {
    xmm a;
    a % a;
}

[[cccc::test(error = "invalid operands to &")]]
void test_no_float_and(void) {
    xmm a;
    a & a;
}

[[cccc::test(error = "invalid operands to <<")]]
void test_no_float_shift(void) {
    xmm a; int n = 1;
    a << n;
}

[[cccc::test(error = "invalid operands to <<")]]
void test_no_float_count(void) {
    xi a;
    a << 1.0;
}

[[cccc::test(error = "invalid operand to unary ~")]]
void test_no_float_complement(void) {
    xmm a;
    ~a;
}

[[cccc::test(error = "may not fit the elements of")]]
void test_no_wide_scalar(void) {
    xs a; int n = 1;
    a + n;
}

[[cccc::test(error = "may not fit the elements of")]]
void test_no_int_to_float_scalar(void) {
    xmm a; int n = 1;
    a + n;
}

[[cccc::test(error = "may not fit the elements of")]]
void test_no_inexact_constant(void) {
    xmm a;
    a + 0.1;
}

[[cccc::test(error = "may not fit the elements of")]]
void test_no_large_constant(void) {
    xc a;
    a + 200;
}

[[cccc::test(error = "may not fit the elements of")]]
void test_no_float_with_ints(void) {
    xi a;
    a + 1.0;
}

[[cccc::test(error = "expected a scalar")]]
void test_no_logical_not(void) {
    xi a;
    !a;
}

[[cccc::test(error = "expected a scalar")]]
void test_no_logical_and(void) {
    xi a;
    a && a;
}

[[cccc::test(error = "expected a scalar")]]
void test_no_condition(void) {
    xi a;
    if (a) {}
}

[[cccc::test(error = "expected a scalar")]]
void test_no_element_choice(void) {
    xi a;
    a ? 1 : 2;
}

[[cccc::test(error = "type mismatch in conditional")]]
void test_no_mixed_choice(void) {
    xi a; xu b; int n = 1;
    n ? a : b;
}

[[cccc::test(error = "type mismatch in conditional")]]
void test_no_choice_with_pointer(void) {
    xi a; int *p, n = 1;
    n ? a : p;
}

[[cccc::test(error = "assigning to type 'int'")]]
void test_no_store_in_scalar(void) {
    xi a; int n = 1;
    n += a;
}

[[cccc::test(error = "not assignable")]]
void test_no_rvalue_element_store(void) {
    xi a;
    (a + a)[1] = 3;
}

[[cccc::test(error = "not assignable")]]
void test_no_rvalue_store(void) {
    xi a;
    (a + a) = a;
}

[[cccc::test(error = "const-qualified")]]
void test_no_const_element_store(void) {
    const xi a = {1};
    a[0] = 1;
}

[[cccc::test(error = "copy the vector first")]]
void test_no_atomic_element(void) {
    _Atomic xi a;
    a[0];
}

[[cccc::test(error = "invalid cast to type 'int'")]]
void test_no_scalar_cast(void) {
    xmm a;
    (int)a;
}

[[cccc::test(error = "add it to a zero vector")]]
void test_no_splat_cast(void) {
    int n = 1;
    (xi)n;
}

[[cccc::test(error = "invalid cast")]]
void test_no_cast_to_other_size(void) {
    xi2 a;
    (xmm)a;
}

[[cccc::test(error = "'__vector\(2\) long' from type '__vector\(2\) long long'")]]
void test_no_long_long_for_long(void) {
    xll a; xl b;
    b = a;
}

[[cccc::test(error = "from type '__vector\(16\) signed char'")]]
void test_no_signed_char_for_char(void) {
    xsc a; xc b;
    b = a;
}

[[cccc::test(error = "not a compile-time constant")]]
void test_no_constant_operation(void) {
    static xi a = (xi){1} + 1;
}

[[cccc::test(error = "power of two of elements")]]
void test_no_three_elements(void) {
    typedef int bad __attribute__((vector_size(12)));
}

[[cccc::test(error = "not '_Bool'")]]
void test_no_bool_elements(void) {
    typedef _Bool bad __attribute__((vector_size(16)));
}

[[cccc::test(error = "not '_Bool'")]]
void test_no_enum_elements(void) {
    enum e { A };
    typedef enum e bad __attribute__((vector_size(16)));
}

[[cccc::test(error = "not '_Bool'")]]
void test_no_bitint_elements(void) {
    typedef _BitInt(32) bad __attribute__((vector_size(16)));
}

[[cccc::test(error = "incompatible types when assigning")]]
void test_no_assign_other_vector(void) {
    xi a;
    xmm b;
    b = a;
}

[[cccc::test(error = "incompatible types when assigning")]]
void test_no_assign_scalar(void) {
    xmm a;
    a = 1.0f;
}

[[cccc::test(error = "incompatible types when initializing")]]
void test_no_init_from_other_vector(void) {
    xi a;
    xmm b = a;
}

[[cccc::test(error = "incompatible types when initializing")]]
void test_no_init_from_other_width(void) {
    ymm a;
    xmm b = a;
}

[[cccc::test(error = "incompatible types when initializing")]]
void test_no_init_from_scalar(void) {
    xmm b = 1.0f;
}

[[cccc::test(error = "incompatible types when initializing")]]
void test_no_braced_vector_element(void) {
    xmm a = {1};
    xmm b = {a};
}

[[cccc::test(error = "not a compile-time constant")]]
void test_no_global_init_from_variable(void) {
    static xmm g = {1, 2, 3, 4};
    static xmm h = g;
}

[[cccc::test(error = "incompatible type for argument 1")]]
void test_no_other_vector_argument(void) {
    void take(xmm);
    xi a;
    take(a);
}

[[cccc::test(error = "incompatible type for argument 1")]]
void test_no_scalar_argument(void) {
    void take(xmm);
    take(1.0f);
}

[[cccc::test(error = "incompatible type for argument 1")]]
void test_no_pointer_argument(void) {
    void take(xmm);
    float *p = 0;
    take(p);
}

[[cccc::test(error = "incompatible types when returning")]]
void test_no_other_vector_result(void) {
    xmm give(xi a) { return a; }
}

[[cccc::test(error = "multiple of the element size")]]
void test_bad_size(void) {
    typedef float odd __attribute__((vector_size(6)));
}

[[cccc::test(error = "needs two vectors of one type")]]
void test_shuffle_other_type(void) {
    xi a; xmm b;
    __builtin_shufflevector(a, b, 0, 1, 2, 3);
}

[[cccc::test(error = "needs a vector, not a value of type 'int'")]]
void test_shuffle_scalar(void) {
    int n = 1;
    __builtin_shufflevector(n, n, 0, 1);
}

[[cccc::test(error = "needs constant integer indices")]]
void test_shuffle_variable_index(void) {
    xi a; int n = 1;
    __builtin_shufflevector(a, a, 0, n);
}

[[cccc::test(error = "index 8 is outside -1 to 7")]]
void test_shuffle_index_range(void) {
    xi a;
    __builtin_shufflevector(a, a, 0, 8);
}

[[cccc::test(error = "a power of two of indices, not 3")]]
void test_shuffle_count(void) {
    xi a;
    __builtin_shufflevector(a, a, 0, 1, 2);
}

[[cccc::test(error = "a vector type of 4 elements")]]
void test_convert_count(void) {
    xi a;
    __builtin_convertvector(a, xi2);
}

[[cccc::test(error = "a vector type of 4 elements")]]
void test_convert_to_scalar(void) {
    xi a;
    __builtin_convertvector(a, int);
}
