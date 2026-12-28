// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected an expression
// A definition applies from where it is written: a file-scope generation
// above it does not see it.

#include <cccc/operators.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("use", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("{ return 20 <.> 22; }"));
    }
}

generate();

[[cccc::comptime(operator("<.>", infix, same("+")))]]
Node *join(Node *a, Node *b) { return Quote("$1 + $2", a, b); }

int main(void) { return use(); }
