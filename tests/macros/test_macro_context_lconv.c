#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include <locale.h>
#pragma cccc shared end

[[cccc::comptime]]
int lconv_type_size(void) {
    struct lconv g;
    return sizeof(g) > 0;
}

[[cccc::comptime]]
void generate_lconv_context_result(void) {
    Obj *fn = MakeFunction("lconv_context_result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(lconv_type_size() ? 42 : 1)));
}

generate_lconv_context_result();

int main(void) {
    return lconv_context_result();
}
