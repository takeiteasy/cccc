// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'g' redeclared as a different kind of symbol

int g;
enum { g };

int main(void) {
    return 42;
}
