// CCCC_FLAGS: -Wlogical-op
// CCCC_EXPECT_STDERR: '&&' with a number as operand \[-Wlogical-op\]

int main(void) {
    int x = 1;
    if (x && 4)
        x = 2;
    return 42;
}
