// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -2
// `t++` uses the old value even when the result is dropped.
int main(void) { int t; t++; return 42; }
