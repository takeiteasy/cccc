# <pthread.h> objects are the host's: a C library and the program lock the same
# mutex and join each other's threads, and <threads.h> works beside it.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac

cat >lib.h <<'C'
#include <pthread.h>
struct shared { pthread_mutex_t lock; pthread_cond_t moved; int count; };
void add_many(struct shared *s, int n);
pthread_t start_adder(struct shared *s);
int join_it(pthread_t t);
C
cat >lib.c <<'C'
#include <unistd.h>
#include "lib.h"
void add_many(struct shared *s, int n) {
    while (n--) {
        pthread_mutex_lock(&s->lock);
        int c = s->count;
        if (n % 64 == 0)
            usleep(10);
        s->count = c + 1;
        pthread_cond_signal(&s->moved);
        pthread_mutex_unlock(&s->lock);
    }
}
static void *adder(void *s) { add_many(s, 1000); return s; }
pthread_t start_adder(struct shared *s) {
    pthread_t t;
    pthread_create(&t, 0, adder, s);
    return t;
}
int join_it(pthread_t t) { return pthread_join(t, 0); }
C
"$cc" -shared -fPIC -o libsh."$ext" lib.c -lpthread || fail "cannot build the test library"

cat >main.c <<'C'
#include <stdio.h>
#include <threads.h>
#include "lib.h"
static struct shared s = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0};
static mtx_t m;
static int c11;
static void *guest(void *arg) {
    for (int i = 0; i < 1000; i++) {
        pthread_mutex_lock(&s.lock);
        s.count++;
        pthread_mutex_unlock(&s.lock);
    }
    add_many(&s, 1000);
    return arg;
}
static int c11_thread(void *arg) {
    mtx_lock(&m);
    c11 += pthread_equal(pthread_self(), *(pthread_t *)arg) ? 100 : 1;
    mtx_unlock(&m);
    return 7;
}
int main(void) {
    pthread_t t[2], lib = start_adder(&s), self = pthread_self();
    thrd_t    c;
    void     *r;
    int       cr;
    mtx_init(&m, mtx_plain);
    for (int i = 0; i < 2; i++)
        pthread_create(&t[i], 0, guest, 0);
    thrd_create(&c, c11_thread, &self);
    pthread_mutex_lock(&s.lock);
    while (s.count < 5000)
        pthread_cond_wait(&s.moved, &s.lock);
    pthread_mutex_unlock(&s.lock);
    int joined = pthread_join(lib, &r) == 0 && r == &s;
    for (int i = 0; i < 2; i++)
        pthread_join(t[i], 0);
    thrd_join(c, &cr);
    printf("%d %d %d %d\n", s.count, joined, c11, cr);
    return 42;
}
C
expect_exit 42 "$CCCC" run -L . -l sh main.c
[ "$(cat out.txt)" = "5000 1 1 7" ] || { cat out.txt err.txt >&2; fail "VM result"; }
expect_exit 42 "$CCCC" run -fthread-safety -L . -l sh main.c
expect_exit 0 "$CCCC" -L . -l sh -o nat main.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nat >native.txt
[ $? -eq 42 ] || fail "native status"
[ "$(cat native.txt)" = "5000 1 1 7" ] || { cat native.txt >&2; fail "native result"; }

# A function the program defines itself wins over the header's.
cat >own.c <<'C'
#include <pthread.h>
#ifdef __APPLE__
static int pthread_mutex_timedlock(pthread_mutex_t *m, const struct timespec *t) { return 42; }
#else
static int own_timedlock(pthread_mutex_t *m, const struct timespec *t) { return 42; }
#define pthread_mutex_timedlock own_timedlock
#endif
int main(void) { return pthread_mutex_timedlock(0, 0); }
C
expect_exit 42 "$CCCC" run own.c
expect_exit 0 "$CCCC" own.c -o own
expect_exit 42 ./own

# Threads that wait on the program's own memory while it ends.
cat >outlive.c <<'C'
#include <pthread.h>
#include <time.h>
static pthread_mutex_t m[4] = {[0 ... 3] = PTHREAD_MUTEX_INITIALIZER};
static pthread_cond_t  c[4] = {[0 ... 3] = PTHREAD_COND_INITIALIZER};
static void *wait_shortly(void *arg) {
    long i = (long)arg;
    pthread_mutex_lock(&m[i]);
    for (;;) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        if ((t.tv_nsec += 100000) < 1000000000)
            pthread_cond_timedwait(&c[i], &m[i], &t);
    }
}
int main(void) {
    pthread_t t;
    for (long i = 0; i < 4; i++) {
        pthread_create(&t, 0, wait_shortly, (void *)i);
        pthread_detach(t);
    }
    nanosleep(&(struct timespec){0, 3000000}, 0);
    return 42;
}
C
for _ in 1 2 3 4 5 6 7 8 9 10; do
    expect_exit 42 "$CCCC" run outlive.c
done

# Nothing of the host's is declared that the host lacks.
[ "$(uname -s)" = Darwin ] || exit 0
echo '#include <pthread.h>
pthread_barrier_t b; int main(void) { return 0; }' >barrier.c
expect_fail "$CCCC" run barrier.c
