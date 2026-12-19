// CCCC_FLAGS: tests/fixtures/testing_multi_tu_helper.c --testing
//
// A second input file includes <cccc/testing.h> for itself: each translation
// unit has its own preprocessor state, so the Assert* macros and
// __builtin_assert_* prototypes must reach every TU, whatever the order of
// the files on the command line.
//
// This file is command-line input 1 (the helper fixture above is input 0),
// exercising exactly the previously-broken order.
#include <cccc/testing.h>
int testing_multi_tu_helper(void);

[[cccc::test]]
void test_multi_tu_second_file(void) {
    AssertEq(testing_multi_tu_helper(), 42);
}
