// -E drops a cccc handler's uses and keeps a namespaced handler's as written.
// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: struct +A \{
// CCCC_EXPECT_STDOUT: struct +\[\[acme::tag\]\] +B \{
// CCCC_EXPECT_STDOUT: \[\[nodiscard\]\] int f\(void\);
// CCCC_REJECT_STDOUT: cccc
// CCCC_REJECT_STDOUT: __attribute__
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("tag"))]] void tag_handler(AttrTarget *t) {
    (void)t;
}
[[cccc::comptime(attribute("acme", "tag"))]] void acme_tag(AttrTarget *t) {
    (void)t;
}
struct @tag A {
    int x;
};
struct [[acme::tag]] B {
    int x;
};
[[nodiscard, cccc::tag]] int f(void);
int main(void) {
    return 42;
}
