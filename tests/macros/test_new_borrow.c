// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'v' is freed twice
// CCCC_EXPECT_STDERR: freed at .*test_new_borrow\.c:17:5
// CCCC_EXPECT_STDERR: 'w' is not freed before this return
// CCCC_EXPECT_STDERR: allocated at .*test_new_borrow\.c:23:15

#include <cccc/borrow.h>
#include <cccc/new.h>

typedef struct { int x, y; } Vec2;

int twice(void) {
    Vec2 *v = new Vec2(1, 2);
    if (!v)
        return 1;
    int x = v->x;
    delete v;
    delete v;
    return x;
}

int leak(void) {
    Vec2 *w = new Vec2(3, 4);
    if (!w)
        return 1;
    return w->x;
}

int fine(void) {
    Vec2 *u = new Vec2(5, 6);
    int   x = u ? u->x : 0;
    delete u;
    return x;
}

int main(void) { return 42; }
