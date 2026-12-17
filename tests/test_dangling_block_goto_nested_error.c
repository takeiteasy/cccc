// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// CCCC_EXPECT_STDOUT: DANGLING STACK POINTER
// A goto out of two nested blocks to a label inside the outer one ends the
// inner block's locals.
int main(void) {
    int *p = 0;
    {
        int outer = 1;
        int *q    = &outer;
        {
            int inner = 2;
            p         = &inner;
            goto done;
        }
    done:
        if (*q != 1)
            return 1;
        return *p;
    }
}
