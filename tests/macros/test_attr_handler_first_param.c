// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: attribute handler 'tag' must take 'AttrTarget \*' as its first parameter
// The handler's signature is checked where it is defined, even with no use.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("tag"))]] void tag(Node *n) {
}

int main(void) {
    return 42;
}
