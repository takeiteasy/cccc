# thrd_exit in main leaves the program's other threads running: they finish
# before the atexit handlers, in the VM and in a native build.
. "$(dirname "$0")/lib.sh"

head='#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
#include <time.h>
static thrd_t main_thread;
static int result;
static void nap(int ms) { struct timespec t = {0, ms * 1000000L}; thrd_sleep(&t, NULL); }
static void bye(void) { printf("bye %d\n", result); }
'

# case <name> <status> <expected output> <program after the head>
case_() {
    printf '%s%s\n' "$head" "$4" >"$1.c"
    printf '%b' "$3" >"$1.want"
    st=0; "$CCCC" run "$1.c" >"$1.vm" 2>"$1.err" || st=$?
    [ $st = "$2" ] || { cat "$1.err"; fail "$1: VM status $st, not $2"; }
    cmp -s "$1.want" "$1.vm" || { cat "$1.vm"; fail "$1: VM output"; }
    "$CCCC" "$1.c" -o "$1.exe" >"$1.err" 2>&1 || { cat "$1.err"; fail "$1: native build"; }
    st=0; "./$1.exe" >"$1.nat" || st=$?
    [ $st = "$2" ] || fail "$1: native status $st, not $2"
    cmp -s "$1.want" "$1.nat" || { cat "$1.nat"; fail "$1: native output"; }
}

case_ waits 0 'worker\nbye 7\n' '
static int work(void *a) { nap(50); puts("worker"); result = 7; return 0; }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); thrd_exit(3); }'

case_ detached 0 'worker\nbye 7\n' '
static int work(void *a) { nap(50); puts("worker"); result = 7; return 0; }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); thrd_detach(t); thrd_exit(3); }'

case_ grandchild 0 'last\nbye 9\n' '
static int last(void *a) { nap(50); puts("last"); result = 9; return 0; }
static int work(void *a) { nap(20); thrd_t t; thrd_create(&t, last, NULL); thrd_detach(t); return 0; }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); thrd_exit(0); }'

case_ exits 5 'bye 0\n' '
static int work(void *a) { nap(30); exit(5); }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); thrd_exit(0); }'

case_ joins_main 0 'main gave 3\nbye 1\n' '
static int work(void *a) { int r = 0; int rc = thrd_join(main_thread, &r); printf("main gave %d\n", r); result = rc == thrd_success; return 0; }
int main(void) { atexit(bye); main_thread = thrd_current(); thrd_t t; thrd_create(&t, work, NULL); nap(20); thrd_exit(3); }'

cat >fault.c <<C
$head
static volatile int zero;
static int work(void *a) { nap(30); return 1 / zero; }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); thrd_exit(0); }
C
expect_exit 255 "$CCCC" run fault.c
grep -q '^bye 0$' out.txt || fail "fault: exit handler"

case_ returns 4 'bye 0\n' '
static int work(void *a) { nap(900); puts("late"); return 0; }
int main(void) { atexit(bye); thrd_t t; thrd_create(&t, work, NULL); return 4; }'

"$CCCC" run -fthread-safety waits.c >ts.out 2>&1 || fail "-fthread-safety status"
grep -q 'DATA RACE' ts.out && { cat ts.out; fail "a finished thread's write is no race"; }
exit 0
