// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=cfi
// CCCC_EXPECT_STDOUT: CFI VIOLATION
// An overwritten return address is reported before the function returns.
static int limit = 4;

static void smash(void) {
    long long buf[1];
    for (int i = 0; i < limit; i++)
        buf[i] = 0x1234; // runs on past the saved bp onto the return address
}

int main(void) {
    smash();
    return 42;
}
