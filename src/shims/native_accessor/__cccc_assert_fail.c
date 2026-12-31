static __attribute__((noreturn)) void __cccc_assert_fail(
    const char *expr, const char *file, int line, const char *func) {
    extern int dprintf(int, const char *, ...);
    dprintf(2, "%s:%d: %s: Assertion '%s' failed.\n", file, line, func, expr);
    __builtin_abort();
}
