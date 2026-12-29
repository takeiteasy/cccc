// CCCC_FLAGS: tests/fixtures/multi_tu_unique_static_a.c --emit=expanded
// CCCC_EXPECT_STDOUT: static int test_1002_helper\(void\)
//
// A static function in an input file that is not the first one is part of the
// output: it is not taken for one that a header supplies.
static int test_1002_helper(void) {
    return 22;
}

int multi_tu_1002_fixture_entry(void);

int main(void) {
    return multi_tu_1002_fixture_entry() + test_1002_helper();
}
