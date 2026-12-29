// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'new' takes a value, not a type

#include <cccc/new.h>

typedef struct { int x, y; } Vec2;
int main(void) { return !new Vec2; }
