// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: attribute 'a::tag' already has a handler, 'first'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("a", "tag"))]] void first(AttrTarget *t) {
    (void)t;
}
[[cccc::comptime(attribute("a", "tag"))]] void second(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
