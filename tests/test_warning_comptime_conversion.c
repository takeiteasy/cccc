// CCCC_FLAGS: -Wfloat-conversion -Wfloat-equal -Wformat
// CCCC_EXPECT_STDERR: \[-Wfloat-conversion\]
// CCCC_EXPECT_STDERR: \[-Wfloat-equal\]
// CCCC_EXPECT_STDERR: \[-Wformat\]

#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>

[[cccc::comptime]] Node *half(void) { return MakeFloatLiteral(2.5); }

int main(void) {
    int x = half();
    printf("%d\n", half());
    return half() == 2.5 && x == 2 ? 42 : 1;
}
