// EXPECT_COMPILE_ERROR
// Regular #include declarations are NOT forwarded to comptime.
// struct lconv from <locale.h> must be unavailable inside the comptime function
// unless the include is inside a comptime or shared block.

#pragma cccc comptime include <cccc/reflection.h>
#include <locale.h>

[[cccc::comptime]]
int lconv_type_size(void) {
    struct lconv g;
    return sizeof(g) > 0;
}

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(lconv_type_size() ? 42 : 1)));
}

generate_result();

int main(void) {
    return result();
}
