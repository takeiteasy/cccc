// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: nesting too deep
// An operator chain deeper than the compiler's stack is an error, not a crash.
#define T10(x) x + x + x + x + x + x + x + x + x + x
#define T1K(x) T10(T10(T10(x)))
#define T100K(x) T10(T10(T1K(x)))
int main(int argc, char **argv) {
    return T100K(argc) + T100K(argc) + T100K(argc);
}
