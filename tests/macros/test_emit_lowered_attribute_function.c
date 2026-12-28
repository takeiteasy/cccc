// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: int made\(void\) \{.    return 42
// A function an attribute handler publishes is in the output.
#include <cccc/reflection.h>

@comptime(attribute("make")) void make(AttrTarget *target) {
    Obj *fn = MakeFunction("made", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    PublishNode(fn);
}

@make
struct S { int a; };

int main(void) {
    return made();
}
