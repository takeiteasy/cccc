# A guest function passed where a host function takes a function pointer
# becomes a host callback, through -l externs and dlsym pointers, and behaves
# as it does in a native build. Callbacks the VM cannot run are refused.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac

cat >lib.c <<'C'
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>
typedef long L;
int apply_ii(int (*f)(int, int), int a, int b) { return f(a, b); }
double apply_mixed(double (*f)(double, float, int), double x) {
    return f(x, 1.5f, 3);
}
L many_ints(L (*f)(L, L, L, L, L, L, L, L, L, L)) {
    return f(1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
}
double many_doubles(double (*f)(double, double, double, double, double,
                                double, double, double, double, double, int)) {
    return f(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 100);
}
char apply_char(char (*f)(char)) { return f(-3); }
float apply_float(float (*f)(float)) { return f(2.5f); }
static void (*stored)(int);
void store(void (*f)(int)) { stored = f; }
void fire(int v) { stored(v); }
void *same(int (*f)(int, int)) { return (void *)f; }
int apply_va(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int (*f)(int, int) = va_arg(ap, int (*)(int, int));
    va_end(ap);
    return f(n, 1);
}
int apply1(int (*f)(int), int v) { return f(v); }
static void *thread_main(void *f) {
    ((void (*)(int))f)(1);
    return 0;
}
void fire_on_thread(void (*f)(int)) {
    pthread_t t;
    pthread_create(&t, 0, thread_main, (void *)f);
    pthread_join(t, 0);
}
static void fire_stored(void) { stored(1); }
void fire_at_exit(void (*f)(int)) {
    stored = f;
    atexit(fire_stored);
}
static int (*handler)(int, int);
void set_handler(int (*f)(int, int)) { handler = f; }
int (*get_handler(void))(int, int) { return handler; }
struct ops { int (*op)(int, int); };
void fill_ops(struct ops *o) { o->op = handler; }
void *keep(void *p) { return p; }
static pthread_t worker;
static void *call_later(void *f) {
    ((void (*)(int))f)(7);
    return 0;
}
void start_worker(void (*f)(int)) { pthread_create(&worker, 0, call_later, (void *)f); }
void join_worker(void) { pthread_join(worker, 0); }
static void *call_then_linger(void *f) {
    ((void (*)(int))f)(7);
    usleep(100000);
    return 0;
}
void start_lingering_worker(void (*f)(int)) {
    pthread_create(&worker, 0, call_then_linger, (void *)f);
    atexit(join_worker);
}
static pthread_mutex_t started_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  started_cond = PTHREAD_COND_INITIALIZER;
static int             started;
void signal_started(void) {
    pthread_mutex_lock(&started_lock);
    started = 1;
    pthread_cond_signal(&started_cond);
    pthread_mutex_unlock(&started_lock);
}
void wait_started(void) {
    pthread_mutex_lock(&started_lock);
    while (!started)
        pthread_cond_wait(&started_cond, &started_lock);
    pthread_mutex_unlock(&started_lock);
}
void sleep_ms(int ms) { usleep(ms * 1000); }
static void *tick(void *f) {
    for (;;) {
        ((void (*)(int))f)(1);
        usleep(100);
    }
    return 0;
}
static void linger(void) { usleep(50000); }
void start_ticker(void (*f)(int)) {
    pthread_t t;
    pthread_create(&t, 0, tick, (void *)f);
    atexit(linger);
}
C
"$cc" -shared -fPIC -o libcb."$ext" lib.c -lpthread ||
    fail "cannot build the test library"

cat >decls.h <<'C'
typedef long L;
int apply_ii(int (*)(int, int), int, int);
double apply_mixed(double (*)(double, float, int), double);
L many_ints(L (*)(L, L, L, L, L, L, L, L, L, L));
double many_doubles(double (*)(double, double, double, double, double, double,
                               double, double, double, double, int));
char apply_char(char (*)(char));
float apply_float(float (*)(float));
void store(void (*)(int));
void fire(int);
void *same(int (*)(int, int));
int apply_va(int, ...);
int apply1(int (*)(int), int);
void fire_on_thread(void (*)(int));
void fire_at_exit(void (*)(int));
void set_handler(int (*)(int, int));
int (*get_handler(void))(int, int);
struct ops { int (*op)(int, int); };
void fill_ops(struct ops *);
void *keep(void *);
void start_worker(void (*)(int));
void join_worker(void);
void start_lingering_worker(void (*)(int));
void signal_started(void);
void wait_started(void);
void sleep_ms(int);
void start_ticker(void (*)(int));
C

cat >calls.c <<'C'
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "decls.h"
static int add(int a, int b) { return a + b; }
static double mix(double x, float y, int z) { return x * y + z; }
static L sum10(L a, L b, L c, L d, L e, L f, L g, L h, L i, L j) {
    return a + b + c + d + e + f + g + h + i + j * 100;
}
static double dsum(double a, double b, double c, double d, double e, double f,
                   double g, double h, double i, double j, int k) {
    return a + b + c + d + e + f + g + h + i + j * 10 + k;
}
static char down(char c) { return (char)(c - 1); }
static float half(float f) { return f / 2; }
static int seen;
static void note(int v) { seen += v; }
static int nested(int a, int b) { return apply_ii(add, a, b) * 2; }
static jmp_buf env;
static int escape(int a, int b) { longjmp(env, a + b); }
int main(void) {
    printf("%d\n", apply_ii(add, 40, 2));
    printf("%g\n", apply_mixed(mix, 2.0));
    printf("%ld\n", many_ints(sum10));
    printf("%g\n", many_doubles(dsum));
    printf("%d\n", apply_char(down));
    printf("%g\n", apply_float(half));
    store(note);
    fire(5);
    fire(37);
    printf("%d\n", seen);
    void *first = same(add);
    void *second = same(add);
    printf("%d\n", first == second);
    printf("%d\n", apply_va(41, add));
    printf("%d\n", apply1(abs, -42));
    printf("%d\n", apply_ii(nested, 20, 1));
    int v = setjmp(env);
    if (!v)
        apply_ii(escape, 40, 2);
    printf("%d\n", v);
    set_handler(add);
    int (*h)(int, int) = get_handler();
    printf("%d %d\n", h == add, h(40, 2));
    struct ops o;
    fill_ops(&o);
    printf("%d %d\n", o.op(30, 12), apply_ii(o.op, 40, 2));
    return 42;
}
C
cat >expected.txt <<'T'
42
6
1045
245
-4
1.25
42
1
42
42
42
42
1 42
42 42
T
expect_exit 42 "$CCCC" run -L . -l cb calls.c
diff expected.txt out.txt >&2 || fail "VM callback results differ"
expect_exit 0 "$CCCC" -L . -l cb -o nativeprog calls.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nativeprog >native.txt
[ $? -eq 42 ] || fail "native reference run did not exit 42"
diff expected.txt native.txt >&2 || fail "native callback results differ"

cat >pointers.c <<'C'
#include <dlfcn.h>
static int add(int a, int b) { return a + b; }
typedef int apply_ii_type(int (*)(int, int), int, int);
int main(int argc, char **argv) {
    void *lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) return 20;
    apply_ii_type *apply = (apply_ii_type *)dlsym(lib, "apply_ii");
    return apply(add, 40, 2);
}
C
expect_exit 42 "$CCCC" run pointers.c -- "./libcb.$ext"

# A fault inside the callback stops the program instead of returning junk.
cat >fault.c <<'C'
#include "decls.h"
static int divide(int a, int b) { return a / (b - b); }
int main(void) { return apply_ii(divide, 1, 2) == 0 ? 42 : 1; }
C
expect_fail "$CCCC" run -L . -l cb fault.c
grep -q "DIVISION BY ZERO" out.txt err.txt || fail "fault not reported"

refused() {
    cat >refused.c
    expect_fail "$CCCC" run -L . -l cb refused.c
    grep -q "$1" out.txt err.txt || fail "expected: $1"
}

refused "cannot be passed to 'apply1': its callback type takes or returns a struct" <<'C'
struct S { int x; };
int apply1(int (*)(struct S), int);
static int get(struct S s) { return s.x; }
int main(void) { return apply1(get, 1); }
C
refused "passed to 'fire_at_exit' was called back after the program ended" <<'C'
#include "decls.h"
static void note(int v) { (void)v; }
int main(void) { fire_at_exit(note); return 42; }
C

# A function converted to another type reaches the host uncallable: warn.
cat >converted.c <<'C'
#include <stdint.h>
#include "decls.h"
static int add(int a, int b) { return a + b; }
int main(void) {
    int (*f)(int, int) = add;
    keep(f);
    keep((void *)&add);
    keep((void *)(intptr_t)42);
    return 42;
}
C
expect_exit 42 "$CCCC" run -Wall -L . -l cb converted.c
[ "$(grep -c "converted to another type reaches host function 'keep'" err.txt)" -eq 2 ] ||
    { cat err.txt >&2; fail "expected two converted-function warnings"; }
expect_exit 42 "$CCCC" run -L . -l cb converted.c
if grep -q warning err.txt; then fail "warning raised without -Wall"; fi

# A library thread calls back: one the host joins inside the call, one that
# runs while the program waits in a later call. Each gets its own
# thread-locals.
cat >threads.c <<'C'
#include <stdio.h>
#include "decls.h"
static _Thread_local int calls;
static int total;
static void note(int v) {
    calls++;
    total += v * calls;
}
int main(void) {
    calls = 100;
    fire_on_thread(note);
    start_worker(note);
    join_worker();
    fire_on_thread(note);
    printf("%d %d\n", total, calls);
    return 42;
}
C
expect_exit 42 "$CCCC" run -L . -l cb threads.c
[ "$(cat out.txt)" = "9 100" ] || { cat out.txt err.txt >&2; fail "thread callbacks"; }
expect_exit 0 "$CCCC" -L . -l cb -o nativethreads threads.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nativethreads >native.txt
[ "$(cat native.txt)" = "9 100" ] || fail "native thread callbacks differ"

# A fault in a callback on a library thread ends the program.
cat >threadfault.c <<'C'
#include "decls.h"
static int zero;
static void divide(int v) { zero = v / zero; }
int main(void) { fire_on_thread(divide); return 42; }
C
expect_exit 255 "$CCCC" run -L . -l cb threadfault.c
grep -q "DIVISION BY ZERO" out.txt err.txt || fail "thread fault not reported"

# The program ends while a library thread is still in a callback that is
# nearly done: teardown waits for it, then exits cleanly.
cat >exitduring.c <<'C'
#include <stdio.h>
#include "decls.h"
static void slow(int v) {
    signal_started();
    sleep_ms(50);
    printf("callback %d\n", v);
}
int main(void) {
    start_worker(slow);
    wait_started();
    return 42;
}
C
expect_exit 42 "$CCCC" run -L . -l cb exitduring.c
[ "$(cat out.txt)" = "callback 7" ] || { cat out.txt err.txt >&2; fail "exit during a callback"; }

# A library thread calls back while the program waits in the VM's own
# blocking calls rather than in a call to the library.
cat >yielding.c <<'C'
#include <stdatomic.h>
#include <threads.h>
#include "decls.h"
static atomic_int done;
static void note(int v) { atomic_store(&done, v); }
int main(void) {
    start_worker(note);
    while (!atomic_load(&done))
        thrd_yield();
    join_worker();
    return atomic_load(&done) == 7 ? 42 : 1;
}
C
expect_exit 42 "$CCCC" run -L . -l cb yielding.c

# A library thread that keeps calling back after main returns is parked:
# the program exits with its own status.
cat >ticker.c <<'C'
#include "decls.h"
static int ticks;
static void tick(int v) { ticks += v; }
int main(void) {
    start_ticker(tick);
    while (ticks < 20)
        sleep_ms(1);
    return 42;
}
C
for _ in 1 2 3 4 5; do
    expect_exit 42 "$CCCC" run -L . -l cb ticker.c
done

# A -l library does not replace cccc's own functions with its dependencies'
# (glibc's thrd_create, reached through libcb's link to libc).
cat >ownthreads.c <<'C'
#include <threads.h>
static int run(void *p) { return *(int *)p; }
int main(void) {
    int v = 42, r = 0;
    thrd_t t;
    thrd_create(&t, run, &v);
    thrd_join(t, &r);
    return r;
}
C
expect_exit 42 "$CCCC" run -L . -l cb ownthreads.c

# The program ends while a library thread's callback is blocked, in a library
# call or on a lock main holds: teardown gives up on it after a short wait.
blocked() {
    cat >blocked.c
    start=$(date +%s)
    expect_exit 42 "$CCCC" run -L . -l cb blocked.c
    [ $(($(date +%s) - start)) -lt 10 ] || fail "exit waited for a blocked callback: $1"
}
blocked "library call" <<'C'
#include "decls.h"
static void stuck(int v) {
    signal_started();
    sleep_ms(60000 + v);
}
int main(void) {
    start_worker(stuck);
    wait_started();
    return 42;
}
C
blocked "guest lock" <<'C'
#include <threads.h>
#include "decls.h"
static mtx_t m;
static void stuck(int v) {
    (void)v;
    signal_started();
    mtx_lock(&m);
}
int main(void) {
    mtx_init(&m, mtx_plain);
    mtx_lock(&m);
    start_worker(stuck);
    wait_started();
    return 42;
}
C

# A thread that takes the GIL while teardown waits, then never blocks, is
# stopped: a library thread's callback, or a guest thread.
blocked "busy callback" <<'C'
#include "decls.h"
static volatile int n;
static void busy(int v) {
    signal_started();
    sleep_ms(100);
    for (;;)
        n += v;
}
int main(void) {
    start_worker(busy);
    wait_started();
    return 42;
}
C
blocked "busy thread" <<'C'
#include <threads.h>
#include "decls.h"
static volatile int n;
static int busy(void *p) {
    (void)p;
    thrd_sleep(&(struct timespec){.tv_nsec = 100000000}, 0);
    for (;;)
        n++;
}
static void stuck(int v) {
    signal_started();
    sleep_ms(60000 + v);
}
int main(void) {
    thrd_t t;
    thrd_create(&t, busy, 0);
    start_worker(stuck);
    wait_started();
    return 42;
}
C

# A library thread that set thread-specific values runs their destructors as
# it exits; a deleted key's does not run.
cat >tssexit.c <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
#include "decls.h"
static tss_t counted, freed, deleted;
static int ran;
static void count(void *p) {
    ran += *(int *)p + 100;
    free(p);
}
static void wrong(void *p) {
    (void)p;
    ran = -1000;
}
static void note(int v) {
    int *p = malloc(sizeof *p);
    *p     = v;
    tss_set(counted, p);
    tss_set(freed, malloc(8));
    tss_set(deleted, &ran);
    tss_delete(deleted);
}
int main(void) {
    tss_create(&counted, count);
    tss_create(&freed, free);
    tss_create(&deleted, wrong);
    start_worker(note);
    join_worker();
    printf("%d\n", ran);
    return 42;
}
C
expect_exit 42 "$CCCC" run -L . -l cb tssexit.c
[ "$(cat out.txt)" = "107" ] || { cat out.txt err.txt >&2; fail "library thread tss destructors"; }
expect_exit 0 "$CCCC" -L . -l cb -o nativetss tssexit.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nativetss >native.txt
[ "$(cat native.txt)" = "107" ] || fail "native tss destructors differ"

# Exit handlers run on main's own stack while a library's thread is inside a
# callback.
cat >outlive.c <<'C'
#include <stdlib.h>
#include <threads.h>
#include "decls.h"
static void check(int v) {
    volatile int local[64];
    for (int i = 0; i < 64; i++)
        local[i] = 77;
    for (int k = 0; k < 100000000; k++) {
        thrd_yield();
        for (int i = 0; i < 64; i++)
            if (local[i] != 77)
                _Exit(13);
    }
}
static int deep(int n) {
    volatile int fill[32];
    for (int i = 0; i < 32; i++)
        fill[i] = n;
    return n ? deep(n - 1) + fill[5] - n : 0;
}
static void handler(void) {
    thrd_yield();
    if (deep(50))
        _Exit(14);
}
int main(void) {
    for (int i = 0; i < 200; i++)
        atexit(i % 2 ? handler : thrd_yield);
    for (int i = 0; i < 4; i++)
        start_ticker(check);
    struct timespec ms = {0, 5000000};
    thrd_sleep(&ms, 0);
    return 42;
}
C
expect_exit 42 "$CCCC" run -L . -l cb outlive.c

# exit() keeps the VM while a library's atexit handler joins a thread that is
# ending with thread-specific values: their destructors are skipped.
cat >tssatexit.c <<'C'
#include <stdatomic.h>
#include <stdlib.h>
#include <threads.h>
#include "decls.h"
static tss_t k;
static atomic_int done;
static void dtor(void *p) { (void)p; }
static void note(int v) {
    tss_set(k, &k);
    atomic_store(&done, v);
}
int main(void) {
    tss_create(&k, dtor);
    start_lingering_worker(note);
    while (!atomic_load(&done))
        thrd_yield();
    exit(42);
}
C
start=$(date +%s)
expect_exit 42 "$CCCC" run -L . -l cb tssatexit.c
[ $(($(date +%s) - start)) -lt 10 ] || fail "exit() waited on a library thread's destructors"
