// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=provenance,arith
// A record holds while its frame is live, in the functions it calls too.
static int *past(int *p) {
    int local = 1, *q = &local;
    return p + (1 + *q);
}

int main(void) {
    int  x = 0;
    int *p = past(&x);
    return p ? 42 : 1;
}
