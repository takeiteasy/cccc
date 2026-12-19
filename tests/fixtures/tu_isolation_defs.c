// Fixture TU1 for tests/test_tu_macro_isolation.c and
// tests/test_tu_guard_isolation.c.
#define TU_ISOLATION_1001_MACRO 20
int tu_isolation_1001_use_a(void) {
    return TU_ISOLATION_1001_MACRO;
}
