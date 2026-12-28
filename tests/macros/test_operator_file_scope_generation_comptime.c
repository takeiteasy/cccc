// CCCC_FLAGS:
// A file-scope generation sees the operators written above it on a comptime
// function, whether the generated code spells the operator or calls the
// function.

#include <cccc/operators.h>
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(operator("<.>", infix, same("+")))]]
Node *join(Node *a, Node *b) { return Quote("$1 + $2", a, b); }

[[cccc::comptime]]
void generate(void) {
    Obj *by_operator = MakeFunction("by_operator", GetType("int"));
    WithFn(by_operator) {
        FnSetBody(by_operator, Quote("{ return 20 <.> 22; }"));
    }
    Obj *by_call = MakeFunction("by_call", GetType("int"));
    WithFn(by_call) {
        FnSetBody(by_call, Quote("{ return join(20, 22); }"));
    }
}

generate();

int main(void) { return by_operator() == by_call() ? by_operator() : 1; }
