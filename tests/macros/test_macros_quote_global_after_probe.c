// Comptime code that reads a global gets a copy of its own; a Quote() built
// afterwards still names the runtime global, not that copy.

#pragma cccc comptime include <cccc/reflection.h>
int gx = 1;

[[cccc::comptime]]
void gen(void) {
    int  probe = gx;
    Obj *fn    = MakeFunction("set_gx", GetType("void"));
    WithFn(fn) {
        FnSetBody(fn, Quote("gx = $1;", MakeIntLiteral(41 + probe)));
    }
    Obj *built = MakeFunction("get_gx", GetType("int"));
    WithFn(built) {
        FnSetBody(built, MakeReturn(MakeVarRef("gx")));
    }
}
gen();

int main(void) {
    set_gx();
    return gx == 42 ? get_gx() : 1;
}
