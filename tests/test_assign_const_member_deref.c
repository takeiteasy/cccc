// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot assign to a struct or union with a const-qualified member
struct S { const int a; };
int main(void) {
    struct S s = {1};
    struct S t = {2};
    struct S *p = &t;
    *p = s;
    return 0;
}
