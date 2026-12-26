// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: -2
// Dropping the value still reads through the pointer.
int main(void) { int *p = 0; (void)*p; return 42; }
