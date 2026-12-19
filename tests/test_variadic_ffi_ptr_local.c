// A variadic-registered FFI call (sscanf, same registration shape as printf)
// taking the address of a stack-local aggregate member as its variadic
// argument was reported to corrupt stack-tag bookkeeping, surfacing as a
// delayed segfault in later, unrelated code. This is the regression guard:
// repeat the pattern many times so a real corruption would show up as a
// crash, not a soft failure.
#include <stdio.h>
#include <string.h>

int main(void) {
    for (int i = 0; i < 500; i++) {
        struct {
            int a;
            int b;
        } pair;
        memset(&pair, 0, sizeof(pair));
        if (sscanf("12 34", "%d %d", &pair.a, &pair.b) != 2)
            return 2;
        if (pair.a != 12 || pair.b != 34)
            return 3;
    }
    return 42;
}
