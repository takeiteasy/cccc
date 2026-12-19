// CCCC_FLAGS: --testing
// Consolidated suite: redeclarations that are valid.

#include <cccc/testing.h>
#pragma cccc suite begin "redeclaration"

typedef int Same;
typedef int Same;
int linked_object;
extern int linked_object;
int linked_object = 3;
int linked_function(void);
int linked_function(void) {
    return 4;
}

[[cccc::test]]
void test_linked_redeclarations(void) {
    extern int linked_object, linked_object;
    int linked_function(void), linked_function(void);
    AssertEq(linked_object + linked_function(), 7);
}

[[cccc::test]]
void test_inner_scope_shadows(void) {
    int linked_object = 1;
    {
        int linked_object = 2;
        AssertEq(linked_object, 2);
        {
            extern int linked_object;
            AssertEq(linked_object, 3);
        }
    }
    int linked_function = 5;
    {
        int linked_function(void);
        AssertEq(linked_function(), 4);
    }
    AssertEq(linked_object + linked_function, 6);
}

static int shadow_parameter(int a) {
    int total = a;
    {
        int a = 10;
        total += a;
    }
    for (int a = 100; a == 100; a++)
        total += a;
    return total;
}

[[cccc::test]]
void test_block_shadows_parameter(void) {
    AssertEq(shadow_parameter(1), 111);
}

[[cccc::test]]
void test_builtin_names_are_free(void) {
    int log = 1, index = 2;
    AssertEq(log + index, 3);
}

[[cccc::test]]
void test_for_body_redeclares(void) {
    int total = 0;
    for (int i = 0; i < 1; i++) {
        int i = 5;
        total += i;
    }
    AssertEq(total, 5);
}

[[cccc::test]]
void test_declarations_after_labels(void) {
    extern int linked_object;
    int total = 0;
again:
    extern int linked_object;
    switch (total) {
        case 0:
            typedef int Count;
            Count one = 1;
            total += one;
        case 1:
            extern int linked_object;
            total += linked_object;
            break;
        default:
            int linked_function(void), local = 5;
            total += linked_function() + local;
    }
last:
    typedef int Other;
    Other more = 10;
    AssertEq(total + more, 14);
}

static int internal_object = 7;
extern int internal_object;

[[cccc::test]]
void test_extern_after_static(void) {
    AssertEq(internal_object, 7);
}

#pragma cccc suite end
