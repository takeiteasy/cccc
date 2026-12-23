// CCCC_FLAGS: --testing
// Suite: comptime code calls functions whose attributes follow the parameters.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime(attribute("noop"))]] void noop(AttrTarget *target) {}

static int standard(void) [[maybe_unused]] { return 30; }
static int custom(void) @noop { return 10; }
static int both(void) [[gnu::noinline]] @noop { return 1; }
static int following(void) { return 1; }

[[cccc::comptime]] Node *sum(void) {
    return MakeIntLiteral(standard() + custom() + both() + following());
}

[[cccc::test]]
void test_suffixed_functions_are_callable(void) {
    AssertEq(sum(), 42);
}
