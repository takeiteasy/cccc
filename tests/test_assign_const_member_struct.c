// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot assign to a struct or union with a const-qualified member
struct S { const int a; int b; };
int main(void) {
    struct S s = {1, 2};
    struct S t = {3, 4};
    t = s;
    return 0;
}
