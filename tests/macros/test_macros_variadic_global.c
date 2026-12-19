// variadic global-generation macros receive string tails.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void gen_funcs(...) {
    for (int i = 0; i < VarargCount(); i = i + 1) {
        const char *name = VarargStrAt(i);
        Obj        *fn   = MakeFunction(name, GetType("int"));
        FnSetBody(fn, MakeReturn(MakeIntLiteral(42 + i)));
    }
}

[[cccc::comptime]]
void gen_fixed_and_tail(char *first, ...) {
    Obj *fixed = MakeFunction(first, GetType("int"));
    FnSetBody(fixed, MakeReturn(MakeIntLiteral(VarargCount())));

    for (int i = 0; i < VarargCount(); i = i + 1) {
        const char *name = VarargStrAt(i);
        Obj        *fn   = MakeFunction(name, GetType("int"));
        FnSetBody(fn, MakeReturn(MakeIntLiteral(20 + i)));
    }
}

gen_funcs(alpha, beta, gamma);
gen_fixed_and_tail(delta, epsilon, zeta);

int main(void) {
    if (alpha() != 42)
        return 1;
    if (beta() != 43)
        return 2;
    if (gamma() != 44)
        return 3;
    if (delta() != 2)
        return 4;
    if (epsilon() != 20)
        return 5;
    if (zeta() != 21)
        return 6;
    return 42;
}
