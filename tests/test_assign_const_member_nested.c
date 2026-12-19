// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot assign to a struct or union with a const-qualified member
struct In { const int x; };
struct Out { struct In in; int y; };
int main(void) {
    struct Out o = {{1}, 2};
    struct Out p = {{3}, 4};
    p = o;
    return 0;
}
