// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: \$1 has statements after it
// `$1;` must not drop the rest of a statement list.
#pragma cccc comptime include <cccc/reflection.h>
static int g_calls;

[[cccc::comptime]] Node *wrap_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "work") != 0)
        return NULL;
    return Quote("{ g_calls++; $1; }", NodeBody(FnBody(fn)));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(wrap_pass));
}
install();

int work(void) {
    int x = 1;
    return x + 41;
}

int main(void) {
    return work();
}
