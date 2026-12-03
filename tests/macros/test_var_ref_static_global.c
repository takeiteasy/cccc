// EXPECT_COMPILE_ERROR: MakeVarRef: 'hidden' is static or constexpr
static int hidden = 42;

[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("get", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeVarRef("hidden")));
    }
}
generate();

int main(void) {
    return get();
}
