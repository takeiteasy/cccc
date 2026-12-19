// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: struct Alpha
// CCCC_EXPECT_STDOUT: struct Beta
// CCCC_REJECT_STDOUT: AttrTarget
// -m output keeps Alpha and Beta distinct and never names AttrTarget.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "fixtures/opaque_handles.h"
#pragma cccc shared end
struct Alpha {
    int tag;
};
struct Beta {
    int tag;
};
Alpha *mk_a(void) {
    static struct Alpha a = {1};
    return &a;
}
Beta *mk_b(void) {
    static struct Beta b = {2};
    return &b;
}
int use_a(Alpha *a) {
    return a->tag == 1 ? 1 : 20;
}
int use_b(Beta *b) {
    return b->tag == 2 ? 2 : 22;
}
[[cccc::comptime]]
Node *check(void) {
    return MakeIntLiteral(0);
}
int main(void) {
    Alpha *a = mk_a();
    Beta  *b = mk_b();
    return use_a(a) + use_b(b) + check() + 39;
}
