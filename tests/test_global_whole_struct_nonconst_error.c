// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: initializer element is not a compile-time constant
struct P { int x; };
struct W { struct P p; };
struct P g = {1};
struct W w = {.p = g};
int main(void) { return 0; }
