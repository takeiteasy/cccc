// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=thread
// CCCC_EXPECT_STDERR: comptime call to 'getenv' denied \(class process\); pass --comptime-allow=process
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#include <threads.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void *arg) {
    (void)arg;
    return getenv("PATH") ? 42 : 42;
}

[[cccc::comptime]]
void gen(void) {
    thrd_t t;
    int    r = 0;
    thrd_create(&t, probe, NULL);
    thrd_join(t, &r);
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(r)));
}

gen();

int main(void) {
    return result();
}
