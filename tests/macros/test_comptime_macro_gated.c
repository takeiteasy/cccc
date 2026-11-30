// A #define from a plain #include is visible to comptime function bodies.
#include "comptime_macro_header.h"

[[cccc::comptime]]
int get_secret(void) {
    return COMPTIME_SECRET;
}

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FunctionSetBody(fn, MakeReturn(MakeIntLiteral(get_secret())));
}

generate_result();

int result(void);

int main(void) {
    return result();
}
