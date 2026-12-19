// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '@deprecated' means \[\[deprecated\]\]
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("deprecated"))]] void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
