// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: __builtin_memset\(&p, 0, sizeof\(p\)\)
// CCCC_REJECT_STDOUT: \(struct \{
// A `{0}` initializer needs no store to a pointer-to-anonymous-struct member,
// so no fresh anonymous struct type is cast to.
#include "fixtures/anon_member_ptr.h"

int main(void) {
    struct Patches p = {0};
    return p.items ? 1 : 42;
}
