// an include in a shared block makes a header available in both runtime and
// comptime. struct lconv must be usable in comptime AND in the runtime TU.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include <locale.h>
#pragma cccc shared end

[[cccc::comptime]]
int lconv_struct_nonempty(void) {
    return (int)sizeof(struct lconv) > 0;
}

[[cccc::comptime]]
void generate_result(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(lconv_struct_nonempty() ? 42 : 1)));
}

generate_result();

int main(void) {
    // struct lconv is also visible in the runtime TU because @shared splices
    // into both.
    struct lconv g;
    (void)g;
    return result();
}
