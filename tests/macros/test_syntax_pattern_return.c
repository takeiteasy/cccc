// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: syntax macro 'm' must return 'Token \*' and not be variadic

[[cccc::comptime(syntax("m ;"))]]
void m(void) {}

int main(void) {
    m;
    return 0;
}
