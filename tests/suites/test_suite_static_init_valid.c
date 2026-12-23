// CCCC_FLAGS: --testing
// Static-storage initializers that are valid compile without a diagnostic.

#include <cccc/testing.h>

int        si_x;
static int (^si_make(int k))(int) {
    return nullptr;
}
static int si_grid[2][2];
void       si_g(int n) { si_x = n; }

// Every form here is valid, and compiles without a diagnostic.
static int   *si_nulls[]   = {0, 0L, 1 - 1, (char)0, '\0', (void *)0, nullptr};
static void (*si_call)(int) = si_g;
static bool   si_truth     = &si_x;
static long   si_address   = (long)&si_x;
static int   *si_fixed     = (int *)16;
static void  *si_any       = &si_x;
static int (*si_rows)[2]   = si_grid;
static char  *si_text      = "ok";
// Two spellings of one block type are compatible.
static int (^(*si_factory)(int))(int) = si_make;

#pragma cccc suite begin "static_init_valid"

[[cccc::test(return = 42)]]
int test_valid_initializers(void) {
    int  *null = 1 - 1;
    bool  b    = &si_x;
    si_call(42);
    for (int i = 0; i < 7; i++)
        if (si_nulls[i])
            return 1;
    return !null && b && si_truth && si_address == (long)&si_x && si_fixed && si_any &&
                   si_rows && si_factory && si_text[0] == 'o'
               ? si_x
               : 2;
}

#pragma cccc suite end
