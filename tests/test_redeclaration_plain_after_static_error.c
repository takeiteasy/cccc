// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: non-static declaration of 'g' follows static declaration

static int g;
int g;

int main(void) {
    return 42;
}
