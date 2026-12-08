// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'g' redeclared as a different kind of symbol

int g = 1;
int g(void);

int main(void) {
    return 42;
}
