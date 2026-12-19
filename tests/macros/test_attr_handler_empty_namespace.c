// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot use the '' namespace
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("", "tag"))]] void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
