// CCCC_FLAGS: --std=c17 -Wimplicit-int -Wold-style-definition
// CCCC_REJECT_STDERR: implicit-int
// CCCC_EXPECT_STDERR: old-style \(K&R\) function definition

int add(a, b)
char a;
long b;
{
    return a + b;
}

int main(void) {
    return add(40, 2);
}
