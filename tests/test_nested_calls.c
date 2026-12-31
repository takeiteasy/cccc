// CCCC_FLAGS: -Wall -Wmaybe-nonnull
// Compile time does not double with each call nested in a later argument:
// at depth 64 that would never end.
#define N4(x) f(1, f(1, f(1, f(1, x))))
#define N16(x) N4(N4(N4(N4(x))))
#define N64(x) N16(N16(N16(N16(x))))

static int f(int a, int b) { return a + b; }

int main(void) {
    int x = 0;
    int nested(int y) { return N64(x + y); }
    int (^block)(void) = ^{ return N64(x); };
    return N64(x) + nested(0) + block() == 192 ? 42 : 1;
}
