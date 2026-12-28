// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: keyed arguments need #include <cccc/arguments.h>

int f(int a);

int main(void) {
    return f(.a = 42);
}
