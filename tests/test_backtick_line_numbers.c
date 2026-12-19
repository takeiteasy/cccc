// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_backtick_line_numbers.c:7: 
#define unused ```
two
lines```
int main(void) {
    return missing;
}
