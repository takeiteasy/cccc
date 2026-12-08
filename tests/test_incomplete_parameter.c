// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: parameter has incomplete type
struct N;
void f(struct N n) {}
int main(void) {
    return 42;
}
