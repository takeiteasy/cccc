// -E prints the bracket form and drops cccc attributes.
// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: \[\[nodiscard\]\]
// CCCC_EXPECT_STDOUT: __attribute__\(\(packed\)\)
// CCCC_EXPECT_STDOUT: "@literal"
// CCCC_REJECT_STDOUT: cccc
// CCCC_REJECT_STDOUT: @nodiscard
#include <cccc/testing.h>
@nodiscard
int f(void);

struct @gnu::packed P {
    int x;
};

@test
void t(void) {
}

const char *s = "@literal"; // @comment

int main(void) {
    return 42;
}
