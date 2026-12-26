// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: int above\(void\).*#ifdef _WIN32.*int within\(void\).*#endif.int plain;.*int below\(void\)
// What a file-scope call generates stays between the emit blocks around it.
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime]]
void gen(char *name) {
    Obj *fn = MakeFunction(name, GetType("int"));
    FnSetBody(fn, Quote("return 42;"));
    PublishNode(fn);
}

gen("above");
#pragma cccc emit begin
#ifdef _WIN32
#pragma cccc emit end
gen("within");
#pragma cccc emit begin
#endif
int plain;
#pragma cccc emit end
gen("below");

int main(void) {
    return 42;
}
