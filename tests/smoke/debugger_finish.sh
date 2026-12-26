# cccc debug: `finish` leaves the selected frame, and a step over a call stays
# in its own frame and thread.
. "$(dirname "$0")/lib.sh"

session() {
    file=$1
    shift
    printf '%s\n' "$@" >session
    "$CCCC" debug "$file" <session >out.txt 2>&1 || true
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
# frame0 "FN at FILE:LINE": the last `bt` starts there.
frame0() {
    got=$(sed -n 's/.*\*#0  //p' out.txt | tail -1)
    [ "$got" = "$1" ] || { cat out.txt >&2; fail "stopped in '$got', not '$1'"; }
}
# last VAR VALUE: the last printed VAR.
last() {
    got=$(sed -n "s/.*$1 = ([a-z ]*) //p" out.txt | tail -1)
    [ "$got" = "$2" ] || { cat out.txt >&2; fail "$1 is $got, not $2"; }
}

cat >f.c <<'E2'
#include <setjmp.h>
#include <signal.h>
int leaf(int x) {
    int y = x + 1;
    return y;
}
int mid(int x) {
    int a = x;
    a += leaf(a);
    a += leaf(a);
    return a;
}
int rec(int n) {
    int r = 0;
    if (n > 0)
        r = rec(n - 1);
    return r + n;
}
int tail(int n) {
    int t = n + 1;
    return t;
}
int calls_tail(int n) {
    int k = n * 2;
    return tail(k);
}
jmp_buf jb;
void deep(int n) {
    if (n == 0)
        longjmp(jb, 1);
    deep(n - 1);
}
int seen;
void on_int(int s) {
    seen = s;
}
int main(void) {
    int v = mid(3);
    v += rec(3);
    v += calls_tail(5);
    if (!setjmp(jb))
        deep(2);
    signal(SIGINT, on_int);
    raise(SIGINT);
    return v + 10;
}
E2

session f.c quit
has 'Starting debugger at main'
session f.c 'break leaf' continue finish bt quit
frame0 'mid at f.c:9'
session f.c 'break mid' continue finish bt quit
frame0 'main at f.c:38'
session f.c 'break 9' continue finish bt quit
frame0 'main at f.c:38'
session f.c 'break leaf' continue 'delete 0' up finish bt quit
frame0 'main at f.c:38'
session f.c 'break 15 if n == 1' continue 'delete 0' finish bt 'print n' quit
frame0 'rec at f.c:16'
last n 2
session f.c 'break tail' continue finish bt quit
frame0 'main at f.c:40'
session f.c 'break calls_tail' continue finish bt quit
frame0 'main at f.c:40'
session f.c 'break 30' continue finish bt quit
frame0 'main at f.c:41'
session f.c 'break on_int' continue finish bt quit
grep -q '\*#0  main at f.c:4[45]' out.txt || { cat out.txt >&2; fail "finish in a signal handler"; }

# A breakpoint on the way still stops, and main runs to its end.
session f.c 'break leaf' 'break mid' continue finish bt quit
frame0 'leaf (at entry) at f.c:4'
rc=0
printf 'break 39\ncontinue\nfinish\n' | "$CCCC" debug f.c >out.txt 2>&1 || rc=$?
[ "$rc" = 42 ] || { cat out.txt >&2; fail "finish in main: exit $rc"; }

cat >th.c <<'E2'
#include <threads.h>
int busy(int n) {
    int s = 0;
    for (int i = 0; i < n; i++)
        s += i & 3;
    return s;
}
int worker(void *p) {
    return busy(400000) < 0;
}
int slow(int n) {
    int s = 1;
    for (int i = 0; i < n; i++)
        s += i & 1;
    return s;
}
int main(void) {
    thrd_t t;
    thrd_create(&t, worker, 0);
    int a = slow(300000);
    thrd_join(t, 0);
    return a > 0 ? 42 : 1;
}
E2
session th.c 'break slow' continue finish bt quit
frame0 'main at th.c:20'
rc=0
printf 'break worker\ncontinue\nfinish\n' | "$CCCC" debug th.c >out.txt 2>&1 || rc=$?
[ "$rc" = 42 ] || { cat out.txt >&2; fail "finish in a thread's first function: exit $rc"; }
