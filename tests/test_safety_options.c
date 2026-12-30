// CCCC_FLAGS: -3 --safety=-stack-canaries,-leaks
// CCCC_NATIVE_SKIP: safety options are VM-only
// Levels and --safety= lists parse left to right; the program just runs.

int main(void) {
    return 42;
}
