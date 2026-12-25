// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: MakeMember: a member of an _Atomic struct or union cannot be accessed
#include <cccc/reflection.h>
typedef struct { int a, b; } Pair;
[[cccc::comptime]] Node *second(Node *p) { return MakeMember(p, "b"); }
int main(void) {
    _Atomic Pair l = {1, 42};
    return second(l);
}
