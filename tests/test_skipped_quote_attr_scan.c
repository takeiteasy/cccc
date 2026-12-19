// A skipped apostrophe does not hide a later [[cccc::test]], which brings in
// testing.h without --testing.
#include <cccc/testing.h>
#if 0
don't
#endif

[[cccc::test]]
void t(void) {
    AssertEq(1, 1);
}

int main(void) {
    return 42;
}
