// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=thread
// CCCC_EXPECT_STDERR: GetType: unknown type name 'nope'
#pragma cccc comptime include <cccc/reflection.h>
#include <threads.h>

[[cccc::comptime]]
int bad(void *arg) {
    (void)arg;
    GetType("nope");
    return 1;
}

[[cccc::comptime]]
Node *run_bad(void) {
    thrd_t t;
    int    r = 0;
    thrd_create(&t, bad, NULL);
    thrd_join(t, &r);
    return MakeIntLiteral(r);
}

int main(void) {
    return run_bad();
}
