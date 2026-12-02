// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: backtick text cannot be stringized
#define S(x) #x
const char *s = S(`a`);
int main(void) {
    return 42;
}
