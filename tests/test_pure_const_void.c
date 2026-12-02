// CCCC_FLAGS: -Wall
// CCCC_EXPECT_STDERR: 'pure' attribute on a function returning 'void' ignored
// CCCC_EXPECT_STDERR: 'const' attribute on a function returning 'void' ignored
__attribute__((pure)) void leading(void);
void trailing(void) __attribute__((const));

int main(void) {
    return 42;
}
