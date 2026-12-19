// Test #include [[cccc::comptime]]: locale.h is visible only during the
// comptime pass. The runtime translation unit never sees struct lconv.

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <locale.h>
#pragma cccc comptime end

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
