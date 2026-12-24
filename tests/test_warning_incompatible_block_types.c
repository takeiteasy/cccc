// CCCC_FLAGS: -Wno-error=incompatible-pointer-types
// CCCC_EXPECT_STDERR: incompatible block types.*\[-Wincompatible-pointer-types\]

int main(void) {
    int (^b)(char *) = ^(int *p) { return 42; };
    return b(0);
}
