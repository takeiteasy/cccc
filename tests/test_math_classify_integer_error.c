// EXPECT_COMPILE_ERROR

// <math.h>'s macros take an integer; the builtins do not.
int main(void) { return __builtin_isnan(1) ? 1 : 42; }
