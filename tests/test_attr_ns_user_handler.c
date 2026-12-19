// CCCC_REJECT_STDERR: is not a
// A handler owns its namespace and name, even one the registry knows elsewhere.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("cold"))]] void cccc_cold(AttrTarget *t) {
    (void)t;
}
[[cccc::comptime(attribute("acme", "cold"))]] void acme_cold(AttrTarget *t) {
    (void)t;
}
@cold int a;
[[acme::cold]] int b;

int main(void) {
    return 42;
}
