// CCCC_FLAGS: -Wno-unknown-attributes
// CCCC_REJECT_STDERR: warning
[[cold]] int main(void) {
    return 42;
}
