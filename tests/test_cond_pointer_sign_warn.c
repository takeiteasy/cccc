// CCCC_FLAGS: -Wpointer-sign
// CCCC_EXPECT_STDERR: differ in signedness.*\[-Wpointer-sign\]

int main(void) {
    int      x  = 42;
    int     *ip = &x;
    unsigned *up = 0;
    int      c  = 1;
    _Static_assert(_Generic(c ? ip : up, void *: 1, default: 0), "void *");
    return *(int *)(c ? ip : up);
}
