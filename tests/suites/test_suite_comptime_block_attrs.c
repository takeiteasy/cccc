#include <cccc/reflection.h>
#include <cccc/testing.h>

// A declaration in a comptime block may start with an attribute in any spelling.
#pragma cccc comptime begin
@noinline int one(void) { return 1; }
@gnu::noinline
@gnu::aligned(16) int two(void) { return 2; }
@gnu::packed struct Pair { char c; int a; };
int three = 3;
__comptime int four(void) { return 4; }
struct [[gnu::packed]] Tight { char c; int a; };
@gnu::unused int five(void) { return sizeof(struct Tight); }
#pragma cccc comptime end

[[cccc::comptime]] Node *sum(void) {
    struct Pair p = {.a = three};
    return MakeIntLiteral(one() * 1000 + two() * 100 + p.a * 10 + four());
}
[[cccc::comptime]] Node *size(void) { return MakeIntLiteral(five()); }

[[cccc::test]] void attributes_stay_in_the_block(void) {
    AssertEq(sum(), 1234);
    AssertEq(size(), 5);
}
