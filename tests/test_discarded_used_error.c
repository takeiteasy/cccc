// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -2
// Dropping the value once does not make a later use fine.
int main(void) { int t; (void)t; int u = t; return u; }
