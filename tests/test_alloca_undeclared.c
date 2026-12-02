// EXPECT_COMPILE_ERROR: call to undeclared function 'alloca'
int main(void) {
    return alloca(16) ? 42 : 1;
}
