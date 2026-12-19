// A union that cannot pass as its first member stays an ordinary union.
// CCCC_FLAGS: -Wattributes
// CCCC_EXPECT_STDERR: 'transparent_union' ignored
typedef union {
    int  small;
    long big;
} __attribute__((transparent_union)) U;

int main(void) {
    return 42;
}
