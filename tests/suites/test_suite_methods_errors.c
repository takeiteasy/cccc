// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests

#include <cccc/methods.h>
#include <cccc/testing.h>

typedef struct {
    int x;
} V;
@method int len(V *v) { return v->x; }
@static_method(V, mk) V v_mk(void) { return (V){1}; }

[[cccc::test(error = "'len' is a method; call it, or name the function 'len'")]]
void test_method_as_value(void) {
    V v;
    v.len;
}

[[cccc::test(error = "'mk' is a method; call it, or name the function 'v_mk'")]]
void test_static_method_as_value(void) {
    V.mk;
}

[[cccc::test(error = "'mk' is a static method; call it through the type")]]
void test_static_through_a_value(void) {
    V v;
    v.mk();
}

[[cccc::test(error = "the type has no method 'nope'")]]
void test_no_such_method(void) {
    V.nope();
}

[[cccc::test(error = "too few arguments")]]
void test_receiver_as_written_is_needed(void) {
    V.len();
}

[[cccc::test(error = "too many arguments")]]
void test_too_many_arguments(void) {
    V v;
    v.len(1);
}

[[cccc::test(error = "a nested function cannot be a method")]]
void test_nested_function(void) {
    int k = 1;
    @method int nested(V *v) { return v->x + k; }
}

[[cccc::test(error = "a struct inside a function cannot have functions")]]
void test_struct_in_a_function(void) {
    struct L {
        int x;
        int f(struct L *l) { return 1; }
    };
}
