// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// A type name holds no name and no value, and nothing follows a declarator in
// its parentheses.
#include <cccc/testing.h>

typedef struct {
    int x, y;
} Vec2;
typedef int Word;

[[cccc::test(suite = "type_names", error = "a type name cannot contain a name")]]
int variable(void) {
    int x = 1;
    return sizeof(Vec2(x));
}

[[cccc::test(suite = "type_names", error = "a type name cannot contain a name")]]
int pointer_to_variable(void) {
    int x = 1;
    return sizeof(int(*x)(int));
}

[[cccc::test(suite = "type_names", error = "expected ')'")]]
int values(void) {
    return sizeof(Vec2(1, 2));
}

[[cccc::test(suite = "type_names", error = "expected ')'")]]
int typeof_values(void) {
    typeof(Vec2(1, 2)) a;
    return sizeof a;
}

[[cccc::test(suite = "type_names", error = "expected ')'")]]
int value_after_name(void) {
    int(a 5);
    return a;
}

[[cccc::test(suite = "type_names")]]
int function_types(void) {
    static_assert(sizeof(Vec2(*)(void)) == sizeof(void *));
    static_assert(sizeof(int(*[3])(Word)) == 3 * sizeof(void *));
    static_assert(_Generic((Vec2(*)(Word))0, Vec2(*)(Word(x)): 1, default: 0));
    static_assert(sizeof(int([3])) == 3 * sizeof(int));
    int(a) = 42;
    return a;
}
