// CCCC_NATIVE_SKIP: VM-only leak detection
// CCCC_FLAGS: -2
// CCCC_REJECT_STDOUT: MEMORY LEAK DETECTED
// What compile-time code allocates is not the program's to free.
#include <cccc/checked.h>
#pragma cccc comptime begin
#include <cccc/reflection.h>
#include <stdlib.h>
Node *make(void) {
    char *p = malloc(100);
    p[0]    = 38;
    return MakeIntLiteral(p[0]);
}
#pragma cccc comptime end

static int second(int *a @array @count(2)) { return a[1]; }

int main(void) {
    int a[2] = {1, 4};
    return make() + second(a);
}
