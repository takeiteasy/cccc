// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests only

// Places that need an expression's type while parsing refuse one that holds a
// comptime call.

#include <cccc/operators.h>
#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
double ct_array[3];
_Atomic int ct_atomic;

struct ct_pair {
    int a, b;
};
struct ct_nested {
    struct ct_pair p;
    int            c;
};
union ct_either {
    int  i;
    long l;
};
union ct_number {
    int   *i;
    float *f;
} __attribute__((transparent_union));
void ct_take_union(union ct_number n);

[[cccc::comptime]] Node *half(void) { return MakeFloatLiteral(2.5); }
[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }
[[cccc::comptime]] Node *arr(void) { return Quote("ct_array"); }

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_sizeof(void) {
    (void)sizeof(half() + 1);
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_typeof(void) {
    typeof(half()) x = 0;
    (void)x;
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_auto(void) {
    auto x = half();
    (void)x;
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_generic(void) {
    (void)_Generic(half(), double: 1, default: 0);
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_switch(void) {
    switch (two()) {
        default:
            break;
    }
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'arr' is not known")]]
void reject_compound_assignment(void) {
    arr()[0] += 1;
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'arr' is not known")]]
void reject_increment(void) {
    arr()[0]++;
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_elvis(void) {
    (void)(two() ?: 1);
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_alignof(void) {
    (void)__alignof__(half());
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'half' is not known")]]
void reject_classify_type(void) {
    (void)__builtin_classify_type(half());
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_threeway(void) {
    (void)(two() <=> 1);
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_call_of_result(void) {
    (void)two()(1);
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_transparent_union(void) {
    ct_take_union(two());
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_block_return(void) {
    (void)^{
        return two();
    };
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_atomic_value(void) {
    ct_atomic += two();
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_elided_struct(void) {
    struct ct_nested n = {two() + 1, 2, 3};
    (void)n;
}

[[cccc::test(expect_compile_error = true,
             error = "type of comptime call 'two' is not known")]]
void reject_elided_union(void) {
    struct {
        union ct_either u;
        int c;
    } n = {two() + 1, 2};
    (void)n;
}
