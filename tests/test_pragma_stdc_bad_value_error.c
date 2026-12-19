// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: expected ON, OFF or DEFAULT after '#pragma STDC FP_CONTRACT'
#pragma STDC FP_CONTRACT MAYBE
int main(void) { return 42; }
