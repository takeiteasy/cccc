// A type and a #define in a comptime block are visible to comptime code.
#include <cccc/reflection.h>
#pragma cccc comptime begin
typedef struct { int v; } Ctx;
#define CT 40
#ifdef CT
static int helper(Ctx *c) { return c->v + CT; }
#endif
#pragma cccc comptime end

[[cccc::comptime]] Node *answer(void) {
    Ctx c = {2};
    return MakeIntLiteral(helper(&c));
}

int main(void) { return answer(); }
