// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: an Obj \* is not a Node \*
// A returned handle must match the return type.

#pragma cccc comptime include <cccc/reflection.h>
int global;

[[cccc::comptime]]
Node *f(void) {
    return FindGlobal("global");
}

int main(void) {
    return f();
}
