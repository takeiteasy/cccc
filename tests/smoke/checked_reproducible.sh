# Compiling a file with checked pointers gives the same bytecode every time.
. "$(dirname "$0")/lib.sh"

cat >late.c <<'C'
#include <cccc/checked.h>
struct vec { int *data @array @count(len); int cap, len; };
static int two[2];
int set(struct vec *a, struct vec *b, struct vec *c, struct vec *d) {
    a->data = two;
    b->data = two;
    c->data = two;
    d->data = two;
    for (int apart = 0; apart < 1; apart++);
    a->len = 1;
    b->len = 1;
    c->len = 1;
    d->len = 1;
    return 0;
}
int main(void) { return 0; }
C

"$CCCC" run -d late.c >first.txt 2>&1 || fail "late.c does not compile"
grep -q ENT3 first.txt || fail "no disassembly"
for i in 1 2 3 4 5 6 7 8; do
    "$CCCC" run -d late.c >next.txt 2>&1
    cmp -s first.txt next.txt || fail "run $i gave other bytecode"
done
