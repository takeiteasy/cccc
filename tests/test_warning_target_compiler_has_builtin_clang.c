// CCCC_FLAGS: -E --output-compiler=clang
// CCCC_EXPECT_STDOUT: ^int b = 1;
int b = __has_builtin(__builtin_assume);
int main(void) {
    return 42;
}
