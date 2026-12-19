// CCCC_FLAGS: -Woverride-init
// CCCC_EXPECT_STDERR: overrides prior initialization of 'i'
// CCCC_EXPECT_STDERR: ^1 warning generated
// CCCC_REJECT_STDERR: warnings generated

struct P {
    int x, y;
};

union U {
    struct P p;
    int      i;
};

int main(void) {
    union U u = {.i = 1, .p.x = 2};
    return u.p.x == 2 ? 42 : 1;
}
