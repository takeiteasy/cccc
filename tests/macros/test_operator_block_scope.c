// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: \[\[cccc::operator\]\] is only allowed at file scope

int main(void) {
    [[cccc::operator("<!>", infix, 100)]]
    int f(int, int);
    return 42;
}
