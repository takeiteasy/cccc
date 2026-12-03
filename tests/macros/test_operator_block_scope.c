// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: an operator definition stands alone at file scope

static int f(int a, int b) { return a - b; }
int main(void) {
    [[cccc::operator("<!>", infix, 100, f)]];
    return 42;
}
