// CCCC_FLAGS: -Wno-error=int-conversion
// CCCC_EXPECT_STDERR: incompatible integer to pointer conversion
// CCCC_EXPECT_STDERR: ^2 warnings generated\.
//
// A value under a range designator is converted, and warned about, once, in static storage too.

static struct {
    int *a, *b;
} si_pairs[3] = {[0 ... 2] = {nullptr, 6}};

int main(void) {
    int *p[3] = {[0 ... 2] = 5};
    return p[0] == p[2] ? 42 : 1;
}
