// Fixture TU1 for tests/test_tu_guard_isolation_1001.c.
#include "tu_isolation_1001_guard.h"
int tu_isolation_1001_guard_a(void) {
    return (int)tu_isolation_1001_box(20);
}
