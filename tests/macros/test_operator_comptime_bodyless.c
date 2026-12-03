// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operator\(\.\.\.\) needs a function definition

[[cccc::comptime(operator("<!>", prefix))]]
Node *f(Node *a);
int main(void) { return 42; }
