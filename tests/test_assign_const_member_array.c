// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot assign to a struct or union with a const-qualified member
struct A { const int a[2]; };
int main(void) {
    struct A a = {{1, 2}};
    struct A b = {{3, 4}};
    b = a;
    return 0;
}
