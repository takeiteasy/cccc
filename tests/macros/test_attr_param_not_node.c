// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 2 \('n'\) of comptime function 'tag' is not 'Node \*'
// An attribute handler receives each attribute argument as a Node *.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("tag"))]] void tag(AttrTarget *t, int n) {
}

@tag(3) int g;

int main(void) {
    return 42;
}
