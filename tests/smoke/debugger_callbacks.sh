# cccc debug: breakpoints, watchpoints, steps and faults in a function that a
# library calls back.
. "$(dirname "$0")/lib.sh"

session() {
    file=$1
    shift
    printf '%s\n' "$@" >session
    rc=0
    "$CCCC" debug "$file" <session >out.txt 2>&1 || rc=$?
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
hits() {
    n=$(grep -cF -- "$1" out.txt || true)
    [ "$n" = "$2" ] || { cat out.txt >&2; fail "'$1' on $n lines, not $2"; }
}
frame0() {
    got=$(sed -n 's/.*\*#0  //p' out.txt | tail -1)
    [ "$got" = "$1" ] || { cat out.txt >&2; fail "stopped in '$got', not '$1'"; }
}
exits() {
    [ "$rc" = "$1" ] || { cat out.txt >&2; fail "exit $rc, not $1"; }
}

cat >cb.c <<'E2'
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
int calls, zero, mode;
int cmp(const void *a, const void *b) {
    int x = *(int *)a, y = *(int *)b;
    calls++;
    return x - y;
}
int sorted(int n) {
    int w[2] = {n, 1};
    qsort(w, 2, sizeof *w, cmp);
    return w[0];
}
jmp_buf jb;
int leave(const void *a, const void *b) {
    longjmp(jb, 1);
}
int bad(const void *a, const void *b) {
    return 1 / zero;
}
void bye(void) {
    puts("bye");
}
int main(void) {
    int v[3] = {3, 1, 2}, k = 2;
    atexit(bye);
    qsort(v, 3, sizeof *v, cmp);
    int *p = bsearch(&k, v, 3, sizeof *v, cmp);
    if (!setjmp(jb))
        qsort(v, 3, sizeof *v, leave);
    k = *p;
    if (mode)
        qsort(v, 3, sizeof *v, bad);
    if (v[0] == 1 && v[2] == 3)
        exit(k + 40);
    return 1;
}
E2
session cb.c 'break cmp' continue bt 'delete 0' finish bt continue
has '#0  cmp at cb.c:6'
frame0 'main at cb.c:28'
exits 42

session cb.c 'watch calls' continue bt continue bt quit
has 'Expression: calls'
hits '#0  cmp at cb.c:' 2

# Every comparison stops, bsearch's too, and a condition selects one.
session cb.c 'break 7 if x == 2 && y == 2' continue bt finish quit
frame0 'cmp at cb.c:7'
session cb.c 'break 8 if sorted(x) == 1 && x == 3' continue 'print x' quit
has 'x = (int) 3'

# `return` decides a comparison; leaving by longjmp ends a `finish`.
cat >two.c <<'E2'
#include <stdlib.h>
int cmp(const void *a, const void *b) {
    return *(int *)a - *(int *)b;
}
int main(void) {
    int v[2] = {42, 1};
    qsort(v, 2, sizeof *v, cmp);
    return v[0];
}
E2
session two.c 'break cmp' continue 'return 0' 'delete 0' continue
exits 42
session cb.c 'break leave' continue finish bt 'delete 0' continue
frame0 'main at cb.c:30'
exits 42

# The exit handler of exit() is a callback too.
session cb.c 'break bye' continue bt continue
frame0 'bye at cb.c:23'
exits 42

sed 's/int calls, zero, mode;/int calls, zero, mode = 1;/' cb.c >bad.c
session bad.c continue bt quit
frame0 'bad at bad.c:20'
hits 'Attempted division by zero' 1
expect_exit 255 "$CCCC" run bad.c
