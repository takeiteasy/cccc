// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --std=c17
// CCCC_EXPECT_STDERR: redefinition of f

int f(a)
int a;
{
    return a;
}

int f(a)
int a;
{
    return a;
}

int main(void) {
    return 42;
}
