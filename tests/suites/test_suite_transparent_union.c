// CCCC_FLAGS: --testing
// Suite: transparent_union arguments, and may_alias.

#include <cccc/testing.h>
#include <stddef.h>

typedef union {
    int   *ip;
    long  *lp;
    float *fp;
} __attribute__((__transparent_union__)) any_ptr;

union __attribute__((transparent_union)) number {
    long n;
    int  small;
};

// A host function takes the first member.
typedef union {
    const char *c;
    char       *m;
} string_arg __attribute__((transparent_union));
size_t strlen(string_arg s);

typedef int __attribute__((may_alias)) aliasing_int;

static int deref(any_ptr a) {
    return a.ip ? *a.ip : -1;
}

static long as_long(union number u) {
    return u.n;
}

[[cccc::test]] void test_member_types(void) {
    int  v = 40;
    long l = 7;
    int  array[2] = {5, 6};
    AssertEq(deref(&v), 40);
    AssertEq(deref(&l), 7);
    AssertEq(deref(array), 5);
    AssertEq(deref(0), -1);
    AssertEq(deref(NULL), -1);
    AssertEq(as_long(3L), 3);
}

[[cccc::test]] void test_union_itself(void) {
    int     v = 9;
    any_ptr same = {&v};
    AssertEq(deref(same), 9);
}

[[cccc::test]] void test_host_function(void) {
    char text[] = "four";
    AssertEq(strlen(text), 4);
}

[[cccc::test]] void test_may_alias(void) {
    float         f = 1.0f;
    aliasing_int *p = (aliasing_int *)&f;
    AssertEq(*p, 0x3f800000);
}
