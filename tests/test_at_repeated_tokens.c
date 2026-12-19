// `@` in tokens that are preprocessed more than once: a macro argument used
// twice, a shared include, and an emit block.
#pragma cccc comptime include <cccc/reflection.h>
#define TWICE(a)                                                               \
    a static int x;                                                            \
    a static int y;
TWICE(@maybe_unused)

#pragma cccc shared begin
#include "test_at_repeated_tokens.h"
#pragma cccc shared end

#pragma cccc emit begin
@maybe_unused static int emitted;
#pragma cccc emit end

@comptime
Node *size_of_shared(void) {
    @maybe_unused int local;
    return MakeIntLiteral(sizeof(shared_q));
}

int main(void) {
    return size_of_shared() + size_of_shared() == 8 ? 42 : 1;
}
