// CCCC_FLAGS: --std=c17 -Wredundant-decls -Wold-style-definition
// CCCC_REJECT_STDERR: redundant redeclaration
// CCCC_EXPECT_STDERR: test_knr_after_prototype_not_redundant.c:7

int f(int);

int f(a)
int a;
{
    return a;
}

int main(void) {
    return f(42);
}
