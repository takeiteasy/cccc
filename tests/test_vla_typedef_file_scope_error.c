// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: variably modified 'Row' at file scope
int length = 3;
typedef int Row[length];

int main(void) {
    return 42;
}
