# Cancelling main and a library's own thread, and cleanup handlers around
# arrays of run-time length and nested blocks.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac

# both <name> <status> <expected output> [option...]
both() {
    prog=$1 status=$2 text=$3
    shift 3
    expect_exit "$status" "$CCCC" run "$@" "$prog.c"
    [ "$(cat out.txt)" = "$text" ] || { cat out.txt err.txt >&2; fail "$prog: VM output"; }
    expect_exit 0 "$CCCC" "$@" -o "$prog.exe" "$prog.c"
    st=0; LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. "./$prog.exe" >native.txt || st=$?
    [ $st -eq "$status" ] || fail "$prog: native status $st"
    [ "$(cat native.txt)" = "$text" ] || { cat native.txt >&2; fail "$prog: native output"; }
}

cat >main_thread.c <<'C'
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static pthread_t mainer;
static void bye(void) { puts("atexit"); }
static void h(void *p) { printf("handler %s\n", (char *)p); }
static void *w(void *a) { usleep(20000); pthread_cancel(mainer); void *r; int rc = pthread_join(mainer, &r); printf("joined %d %d\n", rc, r == PTHREAD_CANCELED); return 0; }
int main(void) { mainer = pthread_self(); atexit(bye); pthread_t t; pthread_create(&t, 0, w, 0);
  pthread_cleanup_push(h, "main"); for (;;) sleep(5); pthread_cleanup_pop(0); return 3; }
C
both main_thread 0 "handler main
joined 0 1
atexit"

# VM only: macOS sometimes misses a cancel in a loop whose calls never block.
cat >host_calls.c <<'C'
#include <pthread.h>
#include <unistd.h>
static int ends[2];
static _Atomic int ready;
static void *w(void *a) { char c; ready = 1; for (int i = 0; i < 5000000 && read(ends[0], &c, 1) == 1; i++) write(ends[1], &c, 1); return 0; }
int main(void) { pthread_t t; void *r; pipe(ends); write(ends[1], "x", 1); pthread_create(&t, 0, w, 0);
  while (!ready) usleep(1000); pthread_cancel(t); pthread_join(t, &r); return r == PTHREAD_CANCELED ? 42 : 1; }
C
expect_exit 42 "$CCCC" run host_calls.c

cat >lib.c <<'C'
#include <pthread.h>
#include <unistd.h>
static void (*cb)(void); static int loops;
static void *run(void *a) { for (;;) { cb(); loops++; usleep(1000); } }
void start(pthread_t *t, void (*f)(void)) { cb = f; pthread_create(t, 0, run, 0); }
C
"$cc" -shared -fPIC -o libowner."$ext" lib.c -lpthread || fail "cannot build the test library"
cat >library_thread.c <<'C'
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
void start(pthread_t *t, void (*f)(void));
static int n, in, handled;
static void h(void *p) { handled++; }
static void cb(void) { n++; pthread_cleanup_push(h, 0); in = 1; for (;;) usleep(1000); pthread_cleanup_pop(0); }
int main(void) { pthread_t t; void *r; start(&t, cb); while (!in) usleep(1000); int c = pthread_cancel(t); int j = pthread_join(t, &r);
  printf("%d %d %d n=%d handled=%d\n", c, j, r == PTHREAD_CANCELED, n, handled); return 42; }
C
both library_thread 42 "0 0 1 n=1 handled=1" -L . -l owner

cat >blocks.c <<'C'
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
struct job { int fd; char *buf; };
static int freed;
static void drop(struct job *j) { free(j->buf); freed++; }
static void *w(void *a) {
  struct job j = {1, malloc(8)};
  int n = 3; int vla[n]; vla[0] = 1;
  pthread_cleanup_push((void (*)(void *))drop, (&(struct job){j.fd, j.buf}));
  for (int i = 0; i < 3; i++) { pthread_cleanup_push(free, malloc(4)); if (i == 1) { pthread_cleanup_push(free, 0); pthread_testcancel(); pthread_cleanup_pop(1); } pthread_cleanup_pop(1); }
  if (a) pthread_exit(a);
  pthread_cleanup_pop(vla[0]);
  return "x"; }
int main(void) { pthread_t t, u; void *r, *q; pthread_create(&t, 0, w, "y"); pthread_join(t, &r); pthread_create(&u, 0, w, 0); pthread_join(u, &q);
 return freed == 2 && !strcmp(r, "y") && !strcmp(q, "x") ? 42 : 1; }
C
both blocks 42 ""
expect_exit 0 "$CCCC" --emit=expanded blocks.c
cp out.txt blocks_expanded.c
"$cc" -w blocks_expanded.c -o blocks_expanded -lpthread || fail "expanded output does not compile"
expect_exit 42 ./blocks_expanded
