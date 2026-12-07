// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: invalid UTF-8 sequence
#define STR(x) #x
const char *s = STR(ÿ);
int main(void) {
    return 42;
}
