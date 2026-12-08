// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: static declaration of 'g' follows non-static declaration

extern int g;
static int g;

int main(void) {
    return 42;
}
