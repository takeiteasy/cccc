// The lowered C carries the attributes the VM does not act on.
// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: __attribute__\(\(used\)\) static int a
// CCCC_EXPECT_STDOUT: __attribute__\(\(visibility\("hidden"\)\)\)
// CCCC_EXPECT_STDOUT: __attribute__\(\(cold\)\) void f
// CCCC_EXPECT_STDOUT: __declspec\(dllexport\)
// CCCC_EXPECT_STDOUT: int renamed __asm__\(__CCCC_ASM_PREFIX__ "other"\)
// CCCC_EXPECT_STDOUT: __attribute__\(\(__may_alias__\)\)
// CCCC_EXPECT_STDOUT: __attribute__\(\(__transparent_union__\)\)
// CCCC_EXPECT_STDOUT: struct __declspec\(align\(4\)\) D \{
__attribute__((used)) static int a = 1;
__attribute__((visibility("hidden"))) int b;
[[gnu::cold]] void f(void) {
}
__declspec(dllexport) int j;
struct __declspec(align(4)) D;
struct __declspec(align(4)) D {
    int a;
} d;
int                     renamed __asm__("other") = 1;
typedef int __attribute__((may_alias)) ai;
typedef union {
    int  *ip;
    long *lp;
} __attribute__((transparent_union)) U;

int main(void) {
    ai x = 0;
    U  u = {0};
    return a + b + j + renamed + x + !u.ip + d.a;
}
