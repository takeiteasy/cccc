// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Consolidated suite: compile-error tests (parse-time, inside function bodies).
//.
#include <cccc/testing.h>
#include <complex.h>

#pragma cccc suite begin "compile_errors"

// --- Bitfields ---

[[cccc::test(expect_compile_error = true)]]
void test_bitfield_negative_width(void) {
    struct S {
        int x : -1;
    };
    (void)(struct S){0};
}

[[cccc::test(expect_compile_error = true)]]
void test_bitfield_too_wide(void) {
    struct S {
        unsigned char x : 9;
    };
    (void)(struct S){0};
}

[[cccc::test(expect_compile_error = true)]]
void test_bitfield_bool_too_wide(void) {
    struct S {
        _Bool x : 2;
    };
    (void)(struct S){0};
}

// --- struct and union members ---

[[cccc::test(expect_compile_error = true, error = "field 'l' has incomplete type")]]
void test_member_incomplete_struct(void) {
    struct W {
        struct nope l;
    };
}

[[cccc::test(expect_compile_error = true, error = "field 'x' has incomplete type")]]
void test_member_incomplete_union(void) {
    union U {
        struct nope x;
    };
}

[[cccc::test(expect_compile_error = true, error = "field 'w' has incomplete type")]]
void test_member_own_type(void) {
    struct W {
        struct W w;
    };
}

[[cccc::test(expect_compile_error = true, error = "field 'n' has incomplete type")]]
void test_member_completed_later(void) {
    typedef struct N N;
    struct W {
        N n;
    };
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_member_flexible_incomplete_element(void) {
    struct W {
        int n;
        struct nope a[];
    };
}

[[cccc::test(expect_compile_error = true, error = "field 'v' declared void")]]
void test_member_void(void) {
    struct W {
        void v;
    };
}

[[cccc::test(expect_compile_error = true, error = "field 'f' declared as a function")]]
void test_member_function(void) {
    struct W {
        int f(void);
    };
}

[[cccc::test(expect_compile_error = true, error = "flexible array member not at end of struct")]]
void test_flexible_array_not_last(void) {
    struct W {
        int a[];
        int b;
    };
}

[[cccc::test(expect_compile_error = true, error = "flexible array member not at end of struct")]]
void test_flexible_array_before_anonymous(void) {
    struct W {
        int n;
        int a[];
        struct {
            int b;
        };
    };
}

[[cccc::test(expect_compile_error = true, error = "expected member name")]]
void test_member_without_name(void) {
    struct W {
        int[];
        int b;
    };
}

// --- array element types ---

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_array_of_incomplete_struct(void) {
    struct N;
    typedef struct N A[2];
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_pointer_to_array_of_incomplete(void) {
    struct N;
    struct N (*p)[3];
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_zero_length_array_of_incomplete(void) {
    struct N;
    struct N a[0];
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_array_of_void(void) {
    void v[3];
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_array_of_unsized_arrays(void) {
    int a[3][];
}

[[cccc::test(expect_compile_error = true, error = "array has incomplete element type")]]
void test_array_parameter_of_incomplete(void) {
    struct N;
    void f(struct N a[]);
}

[[cccc::test(expect_compile_error = true, error = "array of functions")]]
void test_array_of_functions(void) {
    int f[3](void);
}

// --- offsetof ---

[[cccc::test(expect_compile_error = true, error = "member 'a' of an incomplete type")]]
void test_offsetof_incomplete(void) {
    struct N;
    int x = (long)&((struct N *)0)->a;
}

[[cccc::test(expect_compile_error = true, error = "no such member 'zz'")]]
void test_offsetof_unknown_member(void) {
    struct S {
        int a;
    };
    int x = (long)&((struct S *)0)->zz;
    (void)x;
}

// --- operations on incomplete types ---

[[cccc::test(expect_compile_error = true, error = "'sizeof' of an incomplete type")]]
void test_sizeof_incomplete(void) {
    struct N;
    (void)sizeof(struct N);
}

[[cccc::test(expect_compile_error = true, error = "'sizeof' of an incomplete type")]]
void test_sizeof_incomplete_value(void) {
    struct N;
    struct N *p = 0;
    (void)sizeof(*p);
}

[[cccc::test(expect_compile_error = true, error = "'sizeof' of an incomplete type")]]
void test_sizeof_unsized_array(void) {
    (void)sizeof(int[]);
}

[[cccc::test(expect_compile_error = true, error = "'_Alignof' of an incomplete type")]]
void test_alignof_incomplete(void) {
    struct N;
    (void)_Alignof(struct N);
}

[[cccc::test(expect_compile_error = true, error = "arithmetic on a pointer to an incomplete type")]]
void test_add_incomplete_pointer(void) {
    struct N;
    struct N *p = 0;
    p = p + 1;
}

[[cccc::test(expect_compile_error = true, error = "arithmetic on a pointer to an incomplete type")]]
void test_increment_incomplete_pointer(void) {
    struct N;
    struct N *p = 0;
    p++;
}

[[cccc::test(expect_compile_error = true, error = "arithmetic on a pointer to an incomplete type")]]
void test_subscript_incomplete_pointer(void) {
    struct N;
    struct N *p = 0;
    (void)&p[0];
}

[[cccc::test(expect_compile_error = true, error = "arithmetic on a pointer to an incomplete type")]]
void test_subtract_incomplete_pointers(void) {
    struct N;
    struct N *p = 0;
    (void)(p - p);
}

[[cccc::test(expect_compile_error = true, error = "value of incomplete type")]]
void test_discard_incomplete_value(void) {
    struct N;
    struct N *p = 0;
    (void)*p;
}

[[cccc::test(expect_compile_error = true, error = "value of incomplete type")]]
void test_statement_incomplete_value(void) {
    struct N;
    struct N *p = 0;
    *p;
}

[[cccc::test(expect_compile_error = true, error = "value of incomplete type")]]
void test_assign_incomplete_value(void) {
    struct N;
    struct N *p = 0;
    *p = *p;
}

[[cccc::test(expect_compile_error = true, error = "value of incomplete type")]]
void test_pass_incomplete_value(void) {
    struct N;
    struct N *p = 0;
    void take_n(struct N);
    take_n(*p);
}

[[cccc::test(expect_compile_error = true, error = "value of incomplete type")]]
void test_return_incomplete_value(void) {
    struct N;
    struct N make_n(void);
    make_n();
}

[[cccc::test(expect_compile_error = true, error = "compound literal of incomplete type")]]
void test_compound_literal_incomplete(void) {
    struct N;
    (void)&(struct N){};
}

[[cccc::test(expect_compile_error = true, error = "'offsetof' of a bit-field")]]
void test_offsetof_bitfield(void) {
    struct S {
        int  b : 3;
        int *p;
    };
    (void)__builtin_offsetof(struct S, b);
}

[[cccc::test(expect_compile_error = true, error = "'offsetof' subscript needs an array member")]]
void test_offsetof_pointer_subscript(void) {
    struct S {
        int  b : 3;
        int *p;
    };
    (void)__builtin_offsetof(struct S, p[1]);
}

[[cccc::test(expect_compile_error = true, error = "no such member 'zz'")]]
void test_offsetof_unknown_member_constant(void) {
    struct S {
        int a;
    };
    enum { E = __builtin_offsetof(struct S, zz) };
}

[[cccc::test(expect_compile_error = true, error = "no such member 'zz'")]]
void test_offsetof_unknown_member_assert(void) {
    struct S {
        int a;
    };
    static_assert(__builtin_offsetof(struct S, zz) == 0);
}

// --- C23 auto ---

[[cccc::test(expect_compile_error = true)]]
void test_c23_auto_bad_ptr(void) {
    auto *p = 5;
    (void)p;
}

[[cccc::test(error = "cannot be combined with another storage class")]]
void test_c23_auto_combined_static(void) {
    auto static int x = 5;
    (void)x;
}

[[cccc::test(error = "cannot be combined with another storage class")]]
void test_c23_auto_combined_typedef(void) {
    typedef auto int T;
}

[[cccc::test(error = "storage class specifier is not allowed in this context")]]
void test_c23_auto_type_name(void) {
    (void)sizeof(auto int);
}

[[cccc::test(error = "storage class specifier is not allowed in this context")]]
void test_c23_auto_member(void) {
    struct S {
        auto int x;
    };
}

[[cccc::test(error = "invalid storage class for a parameter")]]
void test_c23_auto_parameter(void) {
    int f(int auto x);
}

[[cccc::test(error = "cannot use 'auto' with array or function declarator")]]
void test_c23_auto_function(void) {
    auto f(int);
}

[[cccc::test(expect_compile_error = true)]]
void test_c23_auto_no_init(void) {
    auto x;
    (void)x;
}

// --- Complex comparison order ---

[[cccc::test(expect_compile_error = true)]]
void test_complex_comparison_order(void) {
    double complex z = CMPLX(1.0, 2.0);
    (void)(z < CMPLX(2.0, 3.0));
}

// --- Complex-integer (GNU extension) is unsupported ---
// `_Complex long double` in any specifier order now parses, but a
// bare `_Complex long` with no `double` is GNU's complex-integer extension,
// which cccc has no type for -- it must still be rejected, not silently
// resolved as `long double _Complex`.
[[cccc::test(expect_compile_error = true)]]
void test_complex_long_integer_rejected(void) {
    _Complex long n = 0;
    (void)n;
}

// --- Const violations ---

[[cccc::test(expect_compile_error = true)]]
void test_const_assign(void) {
    const int x = 42;
    x           = 10;
}

[[cccc::test(expect_compile_error = true)]]
void test_const_pointer(void) {
    int        v = 10;
    const int *p = &v;
    *p           = 20;
}

[[cccc::test(expect_compile_error = true)]]
void test_const_ptr(void) {
    int        x = 10, y = 20;
    int *const p = &x;
    p            = &y;
    (void)p;
}

// --- Const-correctness and rvalue targets ---

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_compound_assign(void) {
    const int x  = 1;
    x           += 1;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_post_increment(void) {
    const int x = 1;
    x++;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_pre_increment(void) {
    const int x = 1;
    ++x;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_struct_member_compound(void) {
    struct S {
        int m;
    };
    const struct S s  = {1};
    s.m              += 1;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_deref_cast_assign(void) {
    int v            = 0;
    *(const int *)&v = 1;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_comma_assign(void) {
    int x  = 0;
    (0, x) = 5;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_comma_compound(void) {
    int x   = 0;
    (0, x) += 1;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_comma_postinc(void) {
    int x = 0;
    (0, x)++;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_unary_plus_assign(void) {
    int x = 0;
    +x    = 5;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_unary_plus_postinc(void) {
    int x = 0;
    (+x)++;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_call_member_assign(void) {
    struct S {
        int m;
    };
    struct S (*f)(void) = 0;
    f().m               = 1;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_call_member_preinc(void) {
    struct S {
        int m;
    };
    struct S (*f)(void) = 0;
    ++f().m;
}

[[cccc::test(expect_compile_error = true,
             error                = "expression is not assignable")]]
void test_rvalue_const_call_member_assign(void) {
    struct S {
        int m;
    };
    const struct S (*f)(void) = 0;
    f().m                     = 1;
}

[[cccc::test(expect_compile_error = true,
             error                = "cannot take the address of an rvalue")]]
void test_rvalue_comma_address(void) {
    int  x = 0;
    int *p = &(0, x);
    (void)p;
}

[[cccc::test(expect_compile_error = true,
             error                = "cannot take the address of an rvalue")]]
void test_rvalue_unary_plus_address(void) {
    int  x = 0;
    int *p = &+x;
    (void)p;
}

[[cccc::test(expect_compile_error = true,
             error                = "cannot take the address of an rvalue")]]
void test_rvalue_call_member_address(void) {
    struct S {
        int m;
    };
    struct S (*f)(void) = 0;
    int *p              = &f().m;
    (void)p;
}

// --- Constexpr divide/mod by zero ---

[[cccc::test(expect_compile_error = true)]]
void test_constexpr_div_zero(void) {
    static int a[1 / 0];
    (void)a;
}

[[cccc::test(expect_compile_error = true)]]
void test_constexpr_mod_zero(void) {
    enum { A = 1 % 0 };
    (void)A;
}

// --- Enum errors ---

[[cccc::test(expect_compile_error = true)]]
void test_enum_fwd_no_underlying(void) {
    enum NoBase;
}

[[cccc::test(expect_compile_error = true, error = "must repeat it")]]
void test_enum_definition_drops_fixed_type(void) {
    enum Fixed : int;
    enum Fixed { FX_A = 1 };
    (void)FX_A;
}

[[cccc::test(expect_compile_error = true)]]
void test_enum_underlying_not_integer(void) {
    enum E : float { EA = 0, EB = 1 };
    (void)EA;
}

// --- Undefined variables ---

[[cccc::test(expect_compile_error = true)]]
void test_undefined_var_assign(void) {
    undefined_var = 10;
}

[[cccc::test(expect_compile_error = true)]]
void test_undefined_result_assign(void) {
    result = 42;
}

[[cccc::test(expect_compile_error = true)]]
void test_undefined_x_assign(void) {
    x = 5;
}

// --- Fuzz regression: invalid pointer arithmetic ---

[[cccc::test(expect_compile_error = true)]]
void test_fuzz_regr_invalid_arith(void) {
    int b = 10 - &;
    (void)b;
}

// --- Parser errors with specific stderr ---

// [from test_parser_invalid_operands_error]
[[cccc::test(expect_compile_error = true, error = "cannot add two pointers")]]
void test_parser_invalid_operands_error(void) {
    int *p = 0;
    (void)(p + p);
}

// [from test_parser_no_such_member_error]
struct PErr_Foo {
    int x;
};
[[cccc::test(expect_compile_error = true, error = "no such member")]]
void test_parser_no_such_member_error(void) {
    struct PErr_Foo f;
    (void)(f.bar);
}

// [from test_parser_undefined_variable_error]
[[cccc::test(expect_compile_error = true, error = "undefined variable")]]
void test_parser_undefined_variable_error(void) {
    (void)(undeclared_xyz);
}

// --- C23 constexpr in function body ---

// [from test_constexpr_nonconstant_init_error]
[[cccc::test(expect_compile_error = true,
             error = "constexpr initializer is not a constant expression")]]
void test_constexpr_nonconstant_init_error(void) {
    int           x = 1;
    constexpr int n = x;
    (void)n;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_constexpr_auto_assign_error(void) {
    constexpr auto n = 3;
    n                = 4;
}

[[cccc::test(expect_compile_error = true,
             error = "cannot assign to const-qualified variable")]]
void test_const_auto_assign_error(void) {
    const auto n = 3;
    n            = 4;
}

[[cccc::test(expect_compile_error = true,
             error = "constexpr initializer is not a constant expression")]]
void test_constexpr_auto_nonconstant_init_error(void) {
    int              x = 1;
    constexpr auto n = x;
    (void)n;
}

// --- C23 empty params (C23 default: int f() means f(void)) ---

// [from test_c23_empty_params_error]
[[cccc::test(expect_compile_error = true, error = "too many arguments")]]
void test_c23_empty_params_error(void) {
    int add_ep();
    (void)add_ep(1, 2);
}

// --- C23 compound literal storage class errors (inside function body) ---

// [from test_c23_compound_literal_auto_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_compound_literal_auto_error(void) {
    int *p = &(auto int){7};
    (void)p;
}

// [from test_c23_compound_literal_extern_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_compound_literal_extern_error(void) {
    int *p = &(extern int){7};
    (void)p;
}

// [from test_c23_compound_literal_inline_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_compound_literal_inline_error(void) {
    int *p = &(inline int){7};
    (void)p;
}

// [from test_c23_compound_literal_typedef_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_compound_literal_typedef_error(void) {
    int *p = &(typedef int){7};
    (void)p;
}

// --- C23 duplicate/incompatible type redeclarations ---

// [from test_c23_duplicate_enum_constant_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_duplicate_enum_constant_error(void) {
    enum DupFirst { DUP_CONST_A = 1 };
    enum DupSecond { DUP_CONST_A = 2 };
    (void)(DUP_CONST_A);
}

// [from test_c23_incompatible_enum_redecl_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_incompatible_enum_redecl_error(void) {
    enum IncompBadEnum { INCOMPAT_ENUM_A = 1 };
    enum IncompBadEnum { INCOMPAT_ENUM_A = 2 };
    (void)(INCOMPAT_ENUM_A);
}

// [from test_c23_incompatible_struct_redecl_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_incompatible_struct_redecl_error(void) {
    struct IncompBadStruct {
        int x;
    };
    struct IncompBadStruct {
        long x;
    };
    struct IncompBadStruct s;
    (void)s;
}

// [from test_c23_incompatible_union_redecl_error]
[[cccc::test(expect_compile_error = true)]]
void test_c23_incompatible_union_redecl_error(void) {
    union IncompBadUnion {
        int x;
    };
    union IncompBadUnion {
        long x;
    };
    union IncompBadUnion u;
    (void)u;
}

// --- constexpr error tests ---

// [from test_constexpr_missing_init_error]
[[cccc::test(expect_compile_error = true,
             error = "constexpr object requires an initializer")]]
void test_constexpr_missing_init_error(void) {
    constexpr int ce_no_init;
    (void)ce_no_init;
}

// [from test_constexpr_restrict_error]
[[cccc::test(expect_compile_error = true,
             error = "constexpr object has unsupported type or qualifiers")]]
void test_constexpr_restrict_error(void) {
    int ce_target;
    constexpr int *restrict ce_p = &ce_target;
    (void)ce_p;
}

// [from test_constexpr_volatile_error]
[[cccc::test(expect_compile_error = true,
             error = "constexpr object has unsupported type or qualifiers")]]
void test_constexpr_volatile_error(void) {
    constexpr volatile int ce_vol_n = 1;
    (void)ce_vol_n;
}

// --- static_assert error ---

// [from test_static_assert_no_message_error]
[[cccc::test(expect_compile_error = true, error = "static assertion failed")]]
void test_static_assert_no_message_error(void) {
    static_assert(0);
}

#pragma cccc suite end

// --- struct arguments must match the parameter type ---

struct arg_a {
    int x;
};
struct arg_b {
    double y;
};
int takes_arg_b(struct arg_b b);

[[cccc::test(expect_compile_error = true,
             error                = "incompatible type for argument 1")]]
int test_struct_argument_incompatible(void) {
    struct arg_a a = {1};
    return takes_arg_b(a);
}

[[cccc::test(error = "power of 2 between 8 and 2147483648 bits")]]
void test_alloca_align_not_power_of_two(void) {
    (void)__builtin_alloca_with_align(8, 12);
}

[[cccc::test(error = "power of 2 between 8 and 2147483648 bits")]]
void test_alloca_align_below_a_byte(void) {
    (void)__builtin_alloca_with_align(8, 4);
}

[[cccc::test(error = "power of 2 between 8 and 2147483648 bits")]]
void test_alloca_align_not_constant(void) {
    int bits = 64;
    (void)__builtin_alloca_with_align(8, bits);
}
