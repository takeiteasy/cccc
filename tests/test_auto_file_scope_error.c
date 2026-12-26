// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'auto' beside a type is not allowed at file scope
auto int x = 42;

int main(void) {
    return x;
}
