// CCCC_FLAGS: -Wno-error=incompatible-pointer-types
// CCCC_EXPECT_STDERR: pointer type mismatch in conditional
// expression.*\[-Wincompatible-pointer-types\]

int main(void) {
    int   x  = 42;
    int  *ip = &x;
    long *lp = 0;
    int   c  = 1;
    _Static_assert(_Generic(c ? ip : lp, void *: 1, default: 0), "void *");
    return *(int *)(c ? ip : lp);
}
