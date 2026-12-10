// CCCC_FLAGS: --std=c17 -Wimplicit-int
// CCCC_EXPECT_STDERR: type of 'b' defaults to 'int'.*\[-Wimplicit-int\]
// CCCC_REJECT_STDERR: type of 'a' defaults

int add(a, b)
char a;
{
    return a + b;
}

int main(void) {
    return add(40, 2);
}
