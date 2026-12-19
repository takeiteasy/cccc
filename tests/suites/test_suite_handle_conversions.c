// CCCC_FLAGS: --testing
// The conversions of reflection handles that stay allowed in comptime code.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *take(const Node *n) {
    return (Node *)n;
}

[[cccc::comptime]]
Node *allowed(void) {
    Node *n    = MakeIntLiteral(42);
    void *v    = n;
    Node *back = v;
    Node *none = NULL;
    none       = 0;
    none       = nullptr;
    none       = (void *)0;
    bool b     = n;
    Type *t    = v ? GetType("int") : NULL;
    if (!b || !t || none || !back)
        return MakeIntLiteral(1);
    return take(n);
}

[[cccc::test]]
void handles_convert_to_void_pointers_bool_and_null(void) {
    AssertEq(allowed(), 42);
}
