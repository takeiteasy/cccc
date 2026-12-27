# cccc debug: `print` takes any expression and `watch` anything with an
# address, evaluated in the selected frame.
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
# prints EXPR RESULT: at line 26, `print EXPR` shows RESULT.
prints() {
    session e.c 'break 26' continue "print $1" quit
    has "$1 = $2"
}
# refuses COMMAND MESSAGE
refuses() {
    session e.c 'break 26' continue "$1" quit
    has "$2"
}

cat >e.c <<'E2'
#include <stdlib.h>
#include <threads.h>
#define LIMIT 12
enum color { RED = 3, BLUE };
typedef struct node { int v; struct node *next; unsigned bit : 3; } node;
typedef struct { int x, y; } pt;
int g = 5, arr[4] = {1, 2, 3, 4};
pt gs = {6, 7};
_Thread_local int t = 8;
pt mk(int x) { return (pt){x, x + 1}; }
int twice(int n) { return n * 2; } int cmp(const void *a, const void *b) { return *(int *)a - *(int *)b; }
void bump(void) { g++; }
int inner(node *p, int n) {
    int k = n + 1;
    p->next->v = k;
    return k;
}
int main(void) {
    node b = {2, 0, 1}, a = {1, &b, 5};
    node *h = malloc(sizeof *h), *nul = 0;
    h->v = 11;
    char s[8] = "hey";
    char *q = s;
    int i = 2;
    double d = 0.5;
    int r = inner(&a, i);
    a.next->v = 9;
    arr[i] = 30;
    gs.y = 70;
    h->v = 12;
    t = 88;
    s[1] = 'o';
    return r + *q + !nul + (int)d + 0;
}
E2

prints 'arr[2]' '(int) 3'
prints 'arr[i] + 1' '(int) 4'
prints 'g + 1' '(int) 6'
prints 'gs.y' '(int) 7'
prints 'a.next->v' '(int) 2'
prints 'a.bit' '(unsigned int) 5'
prints '*a.next' '(struct node) {'
prints '*q' '(char) 104'
prints 'q + 1' '(char*) 0x'
prints 'd * 3' '(double) 1.5'
prints 'i > 1 && d < 1' '(int) 1'
prints 'twice(i)' '(int) 4'
prints 'mk(4)' '(struct pt) {'
prints 'mk(4).y' '(int) 5'
prints 'LIMIT' '(int) 12'
prints 'BLUE' '(int) 4'
prints 'sizeof(node)' '(unsigned long) 24'
prints 't' '(int) 8'
prints '10' '(int) 10'
prints 'twice' '('

# An expression may change the program.
session e.c 'print g = 40' 'print bump()' 'print g' quit
has 'g = (int) 41'

refuses 'print nope' "undefined variable 'nope'"
refuses 'print 1 +' 'expected an expression'
refuses 'print nul->v' "'nul->v' is not currently accessible"
refuses 'print *(int *)16' "is not currently accessible"
refuses 'print 0x10' "'0x10' is not currently accessible"
refuses 'print' 'Usage: print/p <expression>'
refuses 'watch a.bit' 'a bit-field has no address to watch'
refuses 'watch g + 1' 'the value has no address to watch'
refuses 'watch' 'Usage: watch <expression>'

# A crash ends the expression, not the session.
for x in 'print nul->next->v' 'watch nul->next->v' 'print cmp(nul, nul)' \
    'print (qsort(nul, 4, 4, cmp), 1)' 'print *(int *)0 + 1' 'print 1 / nul[0].v'; do
    session e.c 'break 26' continue "$x" 'print i' continue
    has 'error: the expression crashed'
    has 'i = (int) 2'
done

# The selected frame.
session e.c 'break 15' continue 'print n * 10' up 'print i * 100' 'print arr[i]' quit
has 'n * 10 = (int) 20'
has 'i * 100 = (int) 200'
has 'arr[i] = (int) 3'

# Watched expressions keep the address they had.
session e.c 'break 26' continue 'delete 0' 'watch a.next->v' 'watch arr[i]' \
    'watch gs.y' 'watch h->v' 'watch t' 'watch *(s + 1)' \
    continue continue continue continue continue continue continue continue
got=$(sed -n 's/^Location: .*e\.c://p' out.txt | tr '\n' ' ')
[ "$got" = '15 27 28 29 30 31 32 ' ] || { cat out.txt >&2; fail "hits at '$got'"; }

# *p is main's b, not inner's.
session e.c 'break 15' continue 'delete 0' 'watch *p->next' continue continue quit
got=$(sed -n 's/^Location: .*e\.c://p' out.txt | tr '\n' ' ')
[ "$got" = '15 27 ' ] || { cat out.txt >&2; fail "hits at '$got'"; }

# An address in the frame that called qsort: the watchpoint ends with it.
cat >c.c <<'E2'
#include <stdlib.h>
#include <threads.h>
int cmp(const void *a, const void *b) { return *(int *)a - *(int *)b; }
int sorted(void) {
    int v[2] = {2, 2};
    qsort(v, 2, sizeof(int), cmp);
    v[0] = v[1] = 5;
    return v[0];
}
int work(void *p) {
    return *(int *)p;
}
int main(void) {
    int m = 37;
    int r = sorted();
    thrd_t t;
    int w;
    thrd_create(&t, work, &m);
    thrd_join(t, &w);
    return r + w;
}
E2
session c.c 'break cmp' continue 'delete 0' 'watch *(int *)a' continue continue quit
has 'New value:  (int) 5'
has 'Watchpoint #0 deleted: the function of *(int *)a has returned'

# Another thread's stack can be read, not watched.
session c.c 'break 11' continue 'print *(int *)p' 'watch *(int *)p' quit
has '*(int *)p = (int) 37'
has "Error: '*(int *)p' is not currently accessible"

# At a function's first instruction only its own variables are out of reach.
cat >f.c <<'E2'
int g = 41;
int f(int n) { return n + g; }
int main(void) { return f(1); }
E2
set --
for i in 1 2 3 4 5 6; do set -- "$@" stepi 'print n + 1' 'print g + 1'; done
session f.c "$@" quit
has "the function's frame is not set up yet"
has 'n + 1 = (int) 2'
[ "$(grep -c 'g + 1 = (int) 42' out.txt)" = 6 ] || { cat out.txt >&2; fail "print at entry"; }
