// Fixture TU1 for tests/test_tu_guard_isolation.c.
#include "tu_isolation_guard.h"
int tu_isolation_guard_a(void) {
    return (int)tu_isolation_1001_box(20);
}
