// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: MemberDefault: needs a function being built, inside WithFn
#include <cccc/constructors.h>
#include <cccc/reflection.h>
@comptime(attribute("ask")) void ask(AttrTarget *t) {
    MemberDefault(StructMemberAt(AttrTargetType(t), 0));
}
@ask
typedef struct { int v = 1; } S;
int main(void) { return 42; }
