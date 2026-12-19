// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: __builtin_memset\(&st, 0, sizeof\(st\)\)
// CCCC_REJECT_STDOUT: __opaque
//
// A host-owned type (mbstate_t, fenv_t, max_align_t) has no member that cccc
// can name in -c=native output, so a zero initializer is only the leading
// memset (or `{ 0 }` for a static) in every shape.
#include <fenv.h>
#include <stddef.h>
#include <wchar.h>

static mbstate_t g_state = {0};
static fenv_t    g_env[2] = {0};
static struct {
    int       n;
    max_align_t m;
} g_wrap = {1};

int main(void) {
    mbstate_t st = {0};
    mbstate_t arr[2] = {0};
    union {
        fenv_t a;
        char   buf[64];
    } u = {};
    max_align_t  max = {0};
    fenv_t      *p   = &(fenv_t){0};
    (void)st, (void)arr, (void)u, (void)max, (void)p, (void)g_state,
        (void)g_env, (void)g_wrap;
    return 42;
}
