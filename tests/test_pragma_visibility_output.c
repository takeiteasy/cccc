// The lowered C carries a visibility region on each declaration, in place of the pragma.
// CCCC_FLAGS: --emit=expanded
// CCCC_HOST_CC
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("hidden"\)\)\) (extern )?int in_region;
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("hidden"\)\)\) void g\(void\);
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("hidden"\)\)\) extern int imported;
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("protected"\)\)\) int nested;
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("default"\)\)\) int explicit_own;
// CCCC_EXPECT_STDOUT: ^int after_pop;
// CCCC_EXPECT_STDOUT: ^void f\(void\) \{
// CCCC_REJECT_STDOUT: #pragma GCC visibility
// CCCC_REJECT_STDOUT: visibility\("hidden"\)\)\) static
// CCCC_REJECT_STDOUT: visibility\("hidden"\)\)\) int after_pop
void f(void);
#pragma GCC visibility push(hidden)
int in_region;
extern int imported;
static int internal_only;
__attribute__((visibility("default"))) int explicit_own;
void g(void) {
    f();
    internal_only = imported;
}
#pragma GCC visibility push(protected)
int nested;
#pragma GCC visibility pop
#pragma GCC visibility pop
int after_pop;
void f(void) {
}
int imported = 1;
int main(void) {
    g();
    return 42;
}
