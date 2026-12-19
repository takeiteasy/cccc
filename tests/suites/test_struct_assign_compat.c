// CCCC_NATIVE_SKIP: negative tests are VM-only
// A struct or union is assigned, initialized, returned, passed and cast only
// from a compatible type.

#include <cccc/testing.h>
struct A {
    int x;
};
struct B {
    int x;
};
union U {
    int i;
};
union V {
    int i;
};
struct W {
    struct A a;
};
struct X {
    struct W w;
};
typedef struct A Alias;

static struct A make_a(void) {
    struct A a = {42};
    return a;
}

[[cccc::test]]
void test_same_type_through_qualifiers_and_typedefs(void) {
    const struct A a = {42};
    Alias          b = a;
    struct A       c;
    c = b;
    AssertEq(c.x, 42);
}

[[cccc::test]]
void test_struct_call_results(void) {
    struct A a = make_a();
    struct A b;
    b = make_a();
    AssertEq(a.x + b.x, 84);
    struct A c = 1 ? a : make_a();
    AssertEq(c.x, 42);
}

[[cccc::test]]
void test_brace_elision_takes_a_member_struct(void) {
    struct A a      = {42};
    struct X x      = {a};
    struct A arr[2] = {a, {1}};
    AssertEq(x.w.a.x, 42);
    AssertEq(arr[0].x + arr[1].x, 43);
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when assigning to type 'struct B' "
                     "from type 'struct A'")]]
void test_assign_other_struct(void) {
    struct A a = {1};
    struct B b;
    b = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'struct B'")]]
void test_init_other_struct(void) {
    struct A a = {1};
    struct B b = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'union V'")]]
void test_init_other_union(void) {
    union U u = {1};
    union V v = u;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when assigning to type 'struct A' "
                     "from type 'int'")]]
void test_assign_scalar_to_struct(void) {
    struct A a;
    a = 3;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'struct A'")]]
void test_init_struct_from_scalar(void) {
    struct A a = 3;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'struct W'")]]
void test_init_outer_struct_without_braces(void) {
    struct A a = {1};
    struct W w = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'int'")]]
void test_init_scalar_from_struct(void) {
    struct A a = {1};
    int      i = a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when assigning to type 'int'")]]
void test_assign_struct_to_scalar(void) {
    struct A a = {1};
    int      i;
    i = a;
}

[[cccc::test(expect_compile_error = true,
             error = "invalid cast to type 'int' from type 'struct A'")]]
void test_cast_struct_to_scalar(void) {
    struct A a = {1};
    int      i = (int)a;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when returning type 'struct A' but "
                     "'struct B' was expected")]]
void test_return_other_struct(void) {
    struct B f(void) { return make_a(); }
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible type for argument 1")]]
void test_struct_argument_to_scalar_parameter(void) {
    int      f(int i);
    struct A a = {1};
    f(a);
}

[[cccc::test(expect_compile_error = true,
             error = "type mismatch in conditional expression")]]
void test_conditional_of_different_structs(void) {
    struct A a = {1};
    struct B b = {2};
    (void)(1 ? a : b).x;
}

[[cccc::test(expect_compile_error = true,
             error = "incompatible types when initializing type 'struct B'")]]
void test_global_from_other_compound_literal(void) {
    static struct B gb = (struct A){5};
}
