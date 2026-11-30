// CCCC_FLAGS: -E --output-compiler=clang -Wno-error=target-compiler
// CCCC_EXPECT_STDERR: warning: nested functions are not supported by clang
// CCCC_EXPECT_STDOUT: int g\(int y\)
int f(int x) {
    int g(int y) {
        return x + y;
    }
    return g(1);
}
int main(void) {
    return 42;
}
