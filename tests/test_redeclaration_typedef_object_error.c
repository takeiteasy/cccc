// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'g' redeclared as a different kind of symbol

typedef int g;
int g;

int main(void) {
    return 42;
}
