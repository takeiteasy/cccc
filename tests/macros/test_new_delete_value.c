// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: delete needs a pointer to a struct or union$

#include <cccc/new.h>

typedef struct { int x, y; } Vec2;
int main(void) { Vec2 v = Vec2(1, 2); delete v; return 42; }
