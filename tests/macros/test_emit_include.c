// Test #include [[cccc::emit]]: the directive is routed to serialized output
// without entering the runtime translation unit.

#pragma cccc emit begin
#include <stddef.h>
#include <stddef.h>
#pragma cccc emit end

[[cccc::comptime]]
void gen_answer(void) {
    Obj *fn = MakeFunction("get_answer", GetType("int"));
    FunctionSetBody(fn, MakeReturn(MakeIntLiteral(42)));
}

gen_answer();

int get_answer(void);

int main(void) {
    return get_answer();
}
