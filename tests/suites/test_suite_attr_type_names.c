// CCCC_FLAGS: --testing
// Suite: custom attributes after a `*` in a type name. Handlers run once a
// file-scope declaration is complete, so a later function reads the counts.

#include <cccc/testing.h>
#include <stdarg.h>
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime]] int runs[8];

[[cccc::comptime(attribute("seen"))]]
void seen_attr(AttrTarget *target, Node *which) {
    int64_t n;
    if (AttrTargetKind(target) != ATTR_TARGET_TYPE_NAME)
        MacroErrorAt(0, "the target should be a type name");
    if (AttrTargetName(target) || TypeKind(AttrTargetType(target)) != TK_PTR)
        MacroErrorAt(0, "the target should be an unnamed pointer");
    if (ConstIntValue(which, &n))
        runs[n]++;
}

[[cccc::comptime]] Node *runs_of(Node *which) {
    int64_t n;
    return MakeIntLiteral(ConstIntValue(which, &n) ? runs[n] : -1);
}

#define SEEN_6(x) (*(int * @seen(6))(x))

#define SEEN_7(x) (*(int * @seen(7))(x))
#define TWICE(x)  (SEEN_7(x) == SEEN_7(x))

// A typedef's own marks are not the type name's.
[[cccc::comptime]] int typedef_runs;
[[cccc::comptime(attribute("on_typedef"))]]
void on_typedef_attr(AttrTarget *target) {
    if (AttrTargetKind(target) != ATTR_TARGET_TYPEDEF)
        MacroErrorAt(0, "the target should be the typedef");
    typedef_runs++;
}
typedef int * @on_typedef global_mark;
[[cccc::comptime]] Node *mark_size(void) {
    return MakeIntLiteral(sizeof(global_mark));
}
[[cccc::comptime]] Node *typedef_run_count(void) {
    return MakeIntLiteral(typedef_runs);
}

[[cccc::test(return = 42)]]
int test_marked_typedefs(void) {
    typedef int * @on_typedef local_mark;
    int  x = 42;
    int *p = &x;
    if (sizeof(local_mark) != mark_size() || *(global_mark)p != 42)
        return 1;
    return *(local_mark)p;
}

static int read_arg(int n, ...) {
    va_list args;
    va_start(args, n);
    int *p = va_arg(args, int * @seen(4));
    va_end(args);
    return *p;
}

[[cccc::test(return = 42)]]
int test_values(void) {
    int  x = 42, *p = &x;
    int *literal = (int * @seen(1)){&x};
    typeof(int * @seen(2)) q = &x;
    int size = sizeof(int * @seen(3)) + _Alignof(int * @seen(3));
    if (size != 2 * sizeof(void *) || *literal != 42 || *q != 42)
        return 1;
    if (_Generic(p, int * @seen(5): 0, default: 1))
        return 2;
    if (SEEN_6(p) != SEEN_6(q) || !TWICE(p))
        return 3;
    return *(int * @seen(0))p == 42 ? read_arg(1, p) : 4;
}

[[cccc::test]]
void test_each_ran_once(void) {
    AssertEq(runs_of(0), 1);
    AssertEq(runs_of(1), 1);
    AssertEq(runs_of(2), 1);
    AssertEq(runs_of(3), 2);
    AssertEq(runs_of(4), 1);
    AssertEq(runs_of(5), 1);
    AssertEq(runs_of(6), 2);
    AssertEq(runs_of(7), 2);
    AssertEq(typedef_run_count(), 2);
}
