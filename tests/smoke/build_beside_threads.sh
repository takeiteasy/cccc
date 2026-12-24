# A @build function's target is the one it returned, whatever threads it left
# running.
. "$(dirname "$0")/lib.sh"

cat >build.c <<'C'
#include <cccc/building.h>
#include <threads.h>
static int churn(void *arg) {
    for (;;)
        thrd_yield();
}
static BuildTarget *target(Builder *ctx, const char *name) {
    BuildTarget *t = RunCustom(ctx, name, "true");
    for (int i = 0; i < 8; i++) {
        thrd_t th;
        thrd_create(&th, churn, 0);
        thrd_detach(th);
    }
    for (int i = 0; i < 20; i++)
        thrd_yield();
    return t;
}
#define T(n) [[cccc::build("default")]] BuildTarget *t##n(Builder *ctx) { return target(ctx, "t" #n); }
#define TEN(n) T(n##0) T(n##1) T(n##2) T(n##3) T(n##4) T(n##5) T(n##6) T(n##7) T(n##8) T(n##9)
TEN(1) TEN(2) TEN(3) TEN(4)
C
expect_exit 0 "$CCCC" build build.c
