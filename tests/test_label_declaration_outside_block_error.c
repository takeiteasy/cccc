// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a label can only be followed by a declaration inside a block

int main(int argc, char **argv) {
    if (argc)
    a:
    b:
        int x = 0;
    return 42;
}
