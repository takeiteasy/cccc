// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --std=c17
// CCCC_EXPECT_STDERR: a parameter list without types is only allowed in a function definition

int g(a);

int main(void) {
    return 42;
}
