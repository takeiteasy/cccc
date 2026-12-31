// CCCC_FLAGS: -Wconversion
// CCCC_EXPECT_STDERR: loses integer precision: int to char

int main(int argc, char **argv) {
    (void)argv;
    signed char s = argc > 1 ? 1 : 200;
    return s < 0 ? 42 : 1;
}
