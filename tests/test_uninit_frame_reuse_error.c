// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=uninit
// CCCC_EXPECT_STDOUT: UNINITIALIZED VARIABLE READ
// A returned frame's written slots are not inherited by the next call's locals.
static int writes(void) {
    int a = 5;
    return a;
}

static int reads(void) {
    int b;
    return b;
}

int main(void) {
    writes();
    return reads();
}
