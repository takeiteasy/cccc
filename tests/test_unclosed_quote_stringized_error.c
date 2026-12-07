// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: unclosed char literal
#define S(x) #x
char *s = S(a '
);
int main(void) {
    return 42;
}
