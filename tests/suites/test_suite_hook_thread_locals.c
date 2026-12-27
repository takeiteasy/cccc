// CCCC_NATIVE_SKIP: once hooks and per-test flags are not supported natively
// Main's thread-locals follow a hook, its test and the teardown as globals do.
#include <cccc/testing.h>

static _Thread_local int local = 1;
static _Thread_local int kept;
static int               global = 1;

[[cccc::test_setup]]
static void each(void) {
    local++;
    global++;
}

[[cccc::test_teardown]]
static void after_each(void) {
    AssertEq(local, global);
}

[[cccc::test_setup(name = "*_named", once)]]
static void named_once(void) {
    kept = 7;
}

[[cccc::test_setup(suite = "fixture", once)]]
static void suite_once(void) {
    local = global = 50;
}

[[cccc::test]]
static void a_setup_is_seen(void) {
    AssertEq(local, 2);
    local = global = 10;
}

[[cccc::test]]
static void each_test_starts_afresh(void) {
    AssertEq(local, 2);
    AssertEq(kept, 0);
}

[[cccc::test(suite = "fixture")]]
static void a_once_setup_is_seen(void) {
    AssertEq(local, 51);
    local = global = 60;
}

[[cccc::test(suite = "fixture")]]
static void a_once_setup_is_restored(void) {
    AssertEq(local, 51);
    AssertEq(kept, 0);
}

[[cccc::test(suite = "fixture")]]
static void opens_named(void) {
    AssertEq(local, 51);
    AssertEq(kept, 7);
}

[[cccc::test(suite = "fixture", exit_code = 51)]]
static int a_forked_test_sees_it(void) {
    return local;
}

[[cccc::test]]
static void a_named_hook_outlives_the_suite(void) {
    AssertEq(local, 2);
    AssertEq(kept, 7);
}

[[cccc::test(flags = "-2")]]
static void a_recompile_runs_the_hooks_again(void) {
    AssertEq(local, 2);
    AssertEq(kept, 7);
}

[[cccc::test]]
static void and_back(void) {
    AssertEq(local, 2);
}
