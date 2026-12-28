// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: @default needs #include <cccc/arguments.h>

int f(int a @default(42));

int main(void) {
    return f();
}
