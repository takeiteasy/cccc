// Expected return: 42
// Zero initializers of host-owned types compile and run under -c=native.
#include <fenv.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>

static mbstate_t g_state   = {0};
static fenv_t    g_env[2]  = {0};
static max_align_t g_max   = {0};

int main(void) {
    mbstate_t   arr[2] = {0};
    fenv_t      env    = {};
    max_align_t max    = {0};
    union {
        fenv_t a;
        char   buf[64];
    } u = {};
    fenv_t *p = &(fenv_t){0};

    unsigned char zero[sizeof(fenv_t)] = {0};
    if (memcmp(&g_env[1], zero, sizeof zero) || memcmp(p, zero, sizeof zero) ||
        memcmp(&env, zero, sizeof zero) || u.buf[63])
        return 1;
    (void)g_state, (void)g_max, (void)arr, (void)max;
    return 42;
}
