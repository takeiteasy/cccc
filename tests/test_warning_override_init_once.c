// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of 'x'
// CCCC_EXPECT_STDERR: ^2 warnings generated

struct P {
    int x, y;
};

struct Q {
    struct P p;
};

int main(void) {
    struct Q q       = {.p = {1, 2}, .p.x = 3};
    int      a[2][2] = {{1, 2}, [0][0] = 3};
    return q.p.x == 3 && a[0][0] == 3 ? 42 : 1;
}
