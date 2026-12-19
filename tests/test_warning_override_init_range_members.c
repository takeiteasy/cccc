// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of 'x'
// CCCC_EXPECT_STDERR: ^2 warnings generated

struct P {
    int x, y;
};

int main(void) {
    struct P a[3] = {[0].x = 1, [1].x = 2, [0 ... 2].x = 3};
    return a[2].x == 3 ? 42 : 1;
}
