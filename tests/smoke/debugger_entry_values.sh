# cccc debug: a breakpoint on a function, or on its first line, sees the
# function's own parameters, not the caller's variables.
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
    if grep -qF -- "$1" out.txt; then
        cat out.txt >&2
        fail "unexpected '$1'"
    fi
}

cat >e.c <<'E2'
#include <stdio.h>
typedef struct { int a, b, c, d, e; } big;
int inner(int n, int k) {
    int r = n * 10, *q = &k;
    *q += 1;
    return r + k;
}
int outer(int n) {
    int k = 77;
    return inner(n + 1, 5) + k;
}
double many(float f, double d, big s, int a, int b, int c, int e, int g, int h,
            int i, int j, int last) {
    return f + d + s.e + a + b + c + e + g + h + i + j + last;
}
int main(void) {
    int n = 100, k = 1;
    big s = {1, 2, 3, 4, 55};
    printf("%d\n", outer(n));
    printf("%.1f\n", many(1.5f, 2.25, s, 1, 2, 3, 4, 5, 6, 7, 8, 99));
    return 41 + k;
}
E2
session e.c 'print n' 'break inner' continue bt 'print n' 'print k' 'return n' \
    continue
has '#0  inner at e.c:4'
has 'n = (int) 101'
has 'k = (int) 5'
lacks 'n = (int) 100'
has 'e.c:10'

session e.c 'break inner if k == 5 && n == 101' continue 'print k' quit
has 'Breakpoint hit'
has 'k = (int) 5'
session e.c 'break 4 if n == 100' continue
lacks 'Breakpoint hit'
session e.c 'break inner' continue 'watch k' continue 'print k' quit
has 'Expression: k'
has 'Location:   e.c:'

session e.c 'break many' continue 'print f' 'print d' 'print s' 'print last' quit
has 'f = (float) 1.5'
has 'd = (double) 2.25'
has 'e = 55'
has 'last = (int) 99'

# `restart` stops in the new frame, and `fix` keeps the breakpoint past setup.
session e.c 'break 5' continue restart bt 'print n' quit
has '#0  inner at e.c:4'
has 'n = (int) 101'
session e.c 'break inner if n == 101' 'fix inner' 'int inner(int k, int n) {' \
    '    return n + k; }' 'delete 0' 'break inner if k == 101' continue \
    'print k' 'print n' quit
has 'k = (int) 101'
has 'n = (int) 5'

