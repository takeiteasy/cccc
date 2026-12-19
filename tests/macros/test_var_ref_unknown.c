// EXPECT_COMPILE_ERROR: MakeVarRef: unknown variable 'missing'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("get", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeVarRef("missing")));
    }
}
generate();

int main(void) {
    return get();
}
