// Under --attr-target=c23, Clang attributes print in clang::.
// CCCC_FLAGS: -E --attr-target=c23 --output-compiler=clang
// CCCC_EXPECT_STDOUT: \[\[clang::unavailable\]\] void u\(void\);
__attribute__((unavailable)) void u(void);
int main(void) {
    return 42;
}
