// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of 'x'
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_REJECT_STDERR: warnings generated

struct P {
    int x, y;
};

int main(void) {
    struct P p    = {5, 6};
    struct P a[1] = {[0] = p, [0].x = 1};
    return a[0].x == 1 ? 42 : 1;
}
