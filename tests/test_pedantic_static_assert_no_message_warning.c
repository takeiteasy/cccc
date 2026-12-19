// CCCC_FLAGS: --std=c17 -Wpedantic
// CCCC_EXPECT_STDERR: warning: '_Static_assert' with no message is a C23 extension \[-Wpedantic\]
_Static_assert(1);
int main(void) {
    return 42;
}
