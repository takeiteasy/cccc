// CCCC_FLAGS: -Werror=unused
// CCCC_REJECT_STDERR: noop|zap|'array'|'count'
// CCCC_EXPECT_STDERR: 'cold' is not a standard attribute
// CCCC_EXPECT_STDERR: 1 warning generated
// A function that comptime code calls is compiled twice and warns once. An
// attribute with a handler is known both times.
#include <cccc/checked.h>
#include <cccc/reflection.h>

[[cccc::comptime(attribute("noop"))]] void noop(AttrTarget *t) {}
[[cccc::comptime(attribute("acme", "zap"))]] void zap(AttrTarget *t) {}

@noop static int one(void) { return 1; }
[[acme::zap]] static int two(void) { return 2; }
static int sum(int *p @array @count(n), int n) {
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}
[[cold]] static int four(void) { return 4; }

[[cccc::comptime]] Node *total(void) {
    int a[2] = {20, 15};
    return MakeIntLiteral(one() + two() + sum(a, 2) + four());
}

int main(void) {
    int a[1] = {0};
    return total() + one() - 1 + two() - 2 + sum(a, 1) + four() - 4;
}
