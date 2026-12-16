// The lowered C carries the GCC option regions on each function defined in them, in place of the pragmas.
// CCCC_FLAGS: --emit=expanded
// CCCC_HOST_CC
// CCCC_EXPECT_STDOUT: __CCCC_OPTIMIZE\("O0"\) int in_region\(void\) \{
// CCCC_EXPECT_STDOUT: __CCCC_OPTIMIZE\("O0"\) int in_region\(void\);
// CCCC_EXPECT_STDOUT: __CCCC_OPTIMIZE\("O0", "O1"\) __attribute__\(\(target\("popcnt,sse4.2"\)\)\) static int nested\(void\) \{
// CCCC_EXPECT_STDOUT: __CCCC_OPTIMIZE\("O3"\) int own\(void\) \{
// CCCC_EXPECT_STDOUT: ^int after_pop\(void\) \{
// CCCC_EXPECT_STDOUT: ^int outer_open\(void\) \{
// CCCC_REJECT_STDOUT: #pragma GCC
#pragma GCC push_options
#pragma GCC optimize("O0")
int in_region(void) { return 1; }
#pragma GCC push_options
#pragma GCC optimize("O1")
#pragma GCC target("popcnt", "sse4.2")
static int nested(void) { return 2; }
#pragma GCC pop_options
__attribute__((optimize("O3"))) int own(void) { return 3; }
#pragma GCC pop_options
int after_pop(void) { return 4; }
#pragma GCC reset_options
int outer_open(void) { return 5; }
int main(void) {
    return in_region() + nested() + own() + after_pop() + outer_open() == 15
               ? 42
               : 1;
}
