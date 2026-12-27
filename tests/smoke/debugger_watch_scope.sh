# cccc debug: a watchpoint on a local ends with the local's frame.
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
lacks() {
    ! grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "unexpected '$1'"; }
}
# values "N N": the new values reported, in order.
values() {
    got=$(sed -n 's/^New value: *([a-z]*) //p' out.txt | tr '\n' ' ')
    [ "$got" = "${1:+$1 }" ] || { cat out.txt >&2; fail "values '$got', not '$1'"; }
}
# ended VAR FILE:LINE: VAR's watchpoint ended, and the program stopped there.
ended() {
    got=$(sed -n "/deleted: the function of $1 has returned/,\$s/^At \([^:]*:[0-9]*\).*/\1/p" out.txt | head -1)
    [ "$got" = "$2" ] || { cat out.txt >&2; fail "$1 ended at '$got', not '$2'"; }
}

cat >s.c <<'E2'
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
jmp_buf jb;
int plain(int n) {
    int k = 0;
    k = n;
    return k;
}
int other(int n) {
    int zz[4];
    for (int i = 0; i < 4; i++)
        zz[i] = n + i;
    return zz[1];
}
int jumps(int n) {
    int k = 0;
    k = n;
    longjmp(jb, k);
}
int leaf(int a) {
    int z = a;
    z += 100;
    return z;
}
int tail(int n) {
    int k = 0;
    k = n;
    return leaf(k);
}
int rec(int n) {
    int k = 0;
    k = n;
    if (n)
        rec(n - 1);
    k += 10;
    return k;
}
int cmp(const void *a, const void *b) {
    int k = 0;
    k = *(int *)a + *(int *)b;
    return *(int *)a - *(int *)b;
}
int three(void) {
    int a = 1, b = 2, c = 3;
    return a + b + c;
}
void bye(void) {
    int q = 1;
    q = 2;
    puts("bye");
}
int main(void) {
    int arr[3] = {2, 2, 2};
    int last = 0;
    atexit(bye);
    plain(1);
    other(20);
    if (!setjmp(jb))
        jumps(2);
    tail(3);
    rec(2);
    qsort(arr, 3, sizeof(int), cmp);
    three();
    last = 5;
    return 42;
}
E2

session s.c 'break 7' continue 'watch k' continue continue continue quit
values '1'
ended k s.c:57
has 'bye'

session s.c 'break 18' continue 'watch k' 'delete 0' continue continue continue
values '2'
ended k s.c:59

# leaf() replaces tail()'s frame.
session s.c 'break 28' continue 'watch k' 'delete 0' continue continue continue
values '3'
ended k s.c:22

# Only the outermost rec()'s k.
session s.c 'break 33' continue 'watch k' 'delete 0' continue continue continue continue
values '2 12'
ended k s.c:62

# `return` ends the frame too; `restart` begins it again.
session s.c 'break 7' continue 'watch k' continue 'return 5' continue quit
ended k s.c:57
session s.c 'break 7' continue 'watch k' 'delete 0' continue restart \
    'print k' continue quit
lacks 'deleted: the function'

# The next comparison's k may be at the same address.
session s.c 'break 41' continue 'watch k' 'delete 0' continue continue continue
values '4'
ended k s.c:63

session s.c 'break 46' continue 'watch a' 'watch b' 'watch c' 'delete 0' \
    continue continue continue continue continue
ended a s.c:64
ended b s.c:64
ended c s.c:64

# main's variable is gone before the exit handler runs.
session s.c 'watch last' continue continue quit
values '5'
has 'Watchpoint #0 deleted: the function or thread of last has ended'
has 'bye'

# exit() runs the handler on the stack main was using, and the handler's
# thread-locals start afresh: neither is a change.
cat >x.c <<'E2'
#include <stdlib.h>
_Thread_local int t = 1;
int fill(void) {
    int z[64];
    for (int i = 0; i < 64; i++)
        z[i] = i + 50;
    return z[2];
}
void bye(void) { fill(); }
int main(int argc, char **argv) {
    int m = 0;
    atexit(bye);
    m = 1;
    if (argc > 1)
        exit(m);
    t = 5;
    return m;
}
E2
session x.c 'watch m' continue continue continue quit
values '1'
printf '%s\n' 'watch m' continue continue continue continue quit >session
"$CCCC" debug x.c -- a <session >out.txt 2>&1 || true
values '1'

cat >t.c <<'E2'
#include <threads.h>
int g;
int work(void *p) {
    int k = 1;
    k = 2;
    g++;
    *(int *)p += k;
    return 0;
}
int main(void) {
    int m = 0;
    for (int i = 0; i < 3; i++) {
        thrd_t t;
        thrd_create(&t, work, &m);
        thrd_join(t, 0);
    }
    return m + g + 33;
}
E2
session t.c 'break 5' continue 'watch k' 'delete 0' continue continue continue
values '2'
has 'deleted: the function or thread of k has ended'
session t.c 'break 12' continue 'watch m' 'watch g' c c c c c c c
values '1 2 2 4 3 6'
