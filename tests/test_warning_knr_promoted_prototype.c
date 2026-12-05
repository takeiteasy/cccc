// CCCC_FLAGS: --std=c17 -Wold-style-definition
// CCCC_EXPECT_STDERR: promoted type of parameter 1 of 'f' does not match
int f(char);
int f(a) char a; { return a; }

int main(void) {
    return f(42);
}
