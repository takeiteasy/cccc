# A runtime error in a callback, an exit handler, a constructor or a thread
# ends the program with status 255, after the remaining exit handlers.
. "$(dirname "$0")/lib.sh"

cat >faults.c <<'C'
#include <ftw.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
static int zero;
static void fail(void) {
#if FAULT == 0
    __builtin_trap();
#elif FAULT == 1
    zero = 1 / zero;
#elif FAULT == 2
    int *p = malloc(8);
    free(p);
    p[0] = 1;
#elif FAULT == 3
    volatile char big[100000];
    big[0] = 1;
    fail();
    big[1] = 1;
#endif
}
static int compare(const void *a, const void *b) { fail(); return 0; }
static int nested(const void *a, const void *b) {
    int v[2] = {2, 1};
    qsort(v, 2, sizeof *v, compare);
    puts("continued");
    return 0;
}
static int visit(const char *p, const struct stat *s, int f) { fail(); return 0; }
static void handler(int sig) { fail(); }
static int thread(void *arg) { fail(); return 0; }
static int sorting_thread(void *arg) { return nested(0, 0); }
static once_flag flag = ONCE_FLAG_INIT;
static tss_t key;
static void drop(void *v) { fail(); }
static int keeping_thread(void *arg) { tss_set(key, &zero); return 0; }
static void first(void) { puts("first"); }
static void last(void) { puts("last"); }
[[gnu::constructor]] static void construct(void) { if (WHERE == 9) { atexit(first); fail(); } }
[[gnu::destructor]] static void destruct(void) { puts("destructor"); if (WHERE == 10) fail(); }
static void join(int (*f)(void *)) {
    thrd_t a, b;
    thrd_create(&a, f, 0);
    thrd_create(&b, f, 0);
    thrd_join(a, 0);
    thrd_join(b, 0);
}
int main(void) {
    int v[3] = {3, 1, 2};
    if (WHERE == 9) puts("continued");
    atexit(first);
    if (WHERE == 7 || WHERE == 8) atexit(fail);
    atexit(last);
    switch (WHERE) {
    case 0: qsort(v, 3, sizeof *v, compare); break;
    case 1: bsearch(v, v, 3, sizeof *v, compare); break;
    case 2: qsort(v, 3, sizeof *v, nested); break;
    case 3: call_once(&flag, fail); break;
    case 4: ftw(".", visit, 4); break;
    case 5: signal(SIGINT, handler); raise(SIGINT); break;
    case 6: tss_create(&key, drop); join(keeping_thread); break;
    case 7: return 0;
    case 8: exit(3);
    case 10: return 0;
    case 11: join(thread); break;
    case 12: join(sorting_thread); break;
    // main is blocked in a library call.
    case 13: { thrd_t t; thrd_create(&t, thread, 0); thrd_sleep(&(struct timespec){.tv_sec = 20}, 0); break; }
    }
    puts("continued");
}
C

run_case() {
    where=$1 fault=$2
    flags=
    [ "$fault" = 2 ] && flags=-2
    "$CCCC" run $flags -DWHERE="$where" -DFAULT="$fault" faults.c \
        >"out$where.$fault" 2>"err$where.$fault"
    got=$?
    want="last first destructor"
    [ "$where" = 9 ] && want="first destructor"
    text=$(grep -E '^(first|last|destructor|continued)$' "out$where.$fault" | tr '\n' ' ')
    [ "$got" = 255 ] && [ "$text" = "$want " ] ||
        echo "where=$where fault=$fault: exit $got, output '$text'"
}

for fault in 0 1 2 3; do
    for where in 0 1 2 3 4 5 6 7 8 9 10 11 12 13; do
        run_case $where $fault >"res$where.$fault" &
    done
    wait
done
cat res* >failed.txt
[ -s failed.txt ] && { cat failed.txt >&2; fail "a runtime error did not end the program"; }

# ftw stops calling a visitor that failed.
[ "$(cat err4.0 | grep -c BTRAP)" = 1 ] || fail "ftw kept calling the visitor"

# In test mode only the failing tests fail.
cat >suite.c <<'C'
#include <cccc/testing.h>
#include <stdlib.h>
#include <threads.h>
static int compare(const void *a, const void *b) { __builtin_trap(); }
static int order(const void *a, const void *b) { return *(int *)a - *(int *)b; }
static int thread(void *arg) { __builtin_trap(); }
[[cccc::test]] int callback(void) { int v[2] = {2, 1}; qsort(v, 2, 4, compare); return 42; }
[[cccc::test]] int worker(void) { thrd_t t; thrd_create(&t, thread, 0); thrd_join(t, 0); return 42; }
[[cccc::test]] int later(void) { int v[2] = {2, 1}; qsort(v, 2, 4, order); AssertEq(v[0], 1); return 42; }
C
expect_exit 1 "$CCCC" --testing suite.c
grep -q '^not ok 1 - callback' out.txt || fail "callback fault not reported"
grep -q '^not ok 2 - worker' out.txt || fail "thread fault not reported"
grep -q '^ok 3 - later' out.txt || fail "the next test did not run"

# The REPL goes on, and later callbacks run.
cat >session.txt <<'C'
#include <stdlib.h>
int bad(const void *a, const void *b) { __builtin_trap(); }
int order(const void *a, const void *b) { return *(int *)a - *(int *)b; }
int v[3] = {3, 1, 2};
qsort(v, 3, 4, bad);
qsort(v, 3, 4, order);
v[0] * 100 + v[2]
C
"$CCCC" repl <session.txt >out.txt 2>&1 || fail "the REPL ended"
grep -q '(int) 103' out.txt || { cat out.txt >&2; fail "callbacks no longer run in the REPL"; }

# Compile-time code stops the compile.
cat >comptime.c <<'C'
#include <cccc/reflection.h>
#include <stdlib.h>
[[cccc::comptime]] int compare(const void *a, const void *b) { __builtin_trap(); }
[[cccc::comptime]] Node *sorted(void) { int v[2] = {2, 1}; qsort(v, 2, 4, compare); return MakeIntLiteral(42); }
int main(void) { return sorted(); }
C
expect_fail "$CCCC" run comptime.c
grep -q "aborted (opcode 'BTRAP' faulted)" err.txt || { cat err.txt >&2; fail "comptime callback fault"; }
exit 0
