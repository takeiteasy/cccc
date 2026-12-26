# cccc debug: `fix` replaces a function of any file, with that file's names.
. "$(dirname "$0")/lib.sh"

# session "ARGS" LINE...: debugs with the lines as input, leaving out.txt.
session() {
    args=$1
    shift
    printf '%s\n' "$@" >session
    # shellcheck disable=SC2086
    "$CCCC" debug $args <session >out.txt 2>&1 || true
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}

cat >a.c <<'EOF'
#include <stdio.h>
#define SCALE 2
#define PICK(x) ((x) * SCALE)
typedef struct { int first; int a; } shape;
extern int shared;
static int secret = 7;
static shape box = {1, 2};
static int val(void) {
    return secret;
}
int b_total(void);
int c_total(void);
int a_only(void) {
    int r = val();
    return r + shared + box.a;
}
int main(void) {
    int n = 0;
    for (int i = 0; i < 2; i++) {
        n = a_only();
        n = n * 1000 + b_total();
    }
    printf("n=%d c=%d\n", n, c_total());
    return 0;
}
EOF
cat >b.c <<'EOF'
#define SCALE 10
typedef struct { char pad[8]; int a; } shape;
int shared = 3;
static int secret = 100;
static shape box = {{0}, 1};
int a_only(void);
static int val(void) {
    return secret;
}
int b_total(void) {
    int r = val();
    return r + box.a;
}
int b_calls_a(void) { return a_only(); }
EOF
cat >c.c <<'EOF'
static int val(void) { return 1000; }
int c_total(void) { return val(); }
EOF
printf '%s\n' '#include <cccc/reflection.h>' \
    '[[cccc::comptime]] int plug(void) { return 1; }' >p.c

for args in "a.c b.c c.c" "c.c b.c a.c" "--plugin=./p.c a.c b.c c.c"; do
    session "$args" 'break a_only' continue \
        'fix val' 'static int val(void) { shape s = {0, PICK(secret)}; return s.a + box.first; }' \
        'fix b.c:val' 'static int val(void) { shape s = {{0}, secret * SCALE}; return s.a; }' \
        'fix c_total' 'int helper(void) { return 5; } int c_total(void) { return val() + helper(); }' \
        'delete 0' continue quit
    has 'n=21001 c=1005'
done

# A refused body leaves both files' names as they were.
session 'a.c b.c c.c' 'break a_only' continue \
    'fix b.c:val' 'static int val(void) { int nope = ; return SCALE; }' \
    'fix b.c:val' 'static int val(void) { return nope; }' \
    'fix b.c:val' 'static int val(void) { return 1; }' 'print secret' \
    'fix a_only' 'int a_only(void) { return secret + SCALE; }' \
    restart 'delete 0' continue quit
has "undefined variable 'nope'"
has 'secret = (int) 7'
has 'Breakpoint #0 moved'
has 'n=9002 c=1000'

session 'a.c b.c c.c' 'break main' 'break c_total' 'delete 0' continue \
    'fix nope' 'int nope;' 'fix a.c:nope' 'int nope;' \
    'fix val' 'static int other(void) { return 1; }' quit
has "error: Function 'nope' not found"
has "error: Function 'a.c:nope' not found"
has 'error: the new source does not define val'

cat >d.c <<'EOF'
int b_total(void);
int main(void) {
    int n = b_total();
    return n;
}
int a_only(void) { return 0; }
EOF
session 'd.c b.c c.c' 'fix val' 'int val;' 'break 4 if nope == 1' continue quit
has "error: several files define 'val'; name one"
has "undefined variable 'nope'"

# Each file that includes a header has its own copy of a static function.
echo 'static inline int hv(void) { return 1; }' >sh.h
printf '%s\n' '#include "sh.h"' 'int x1(void) { return hv(); }' >x.c
printf '%s\n' '#include "sh.h"' '#include <stdio.h>' 'int x1(void);' \
    'int main(void) { printf("n=%d %d\n", x1(), hv()); return 0; }' >y.c
session 'x.c y.c' 'break x1' continue \
    'fix y.c:hv' 'static inline int hv(void) { return 3; }' \
    'fix sh.h:hv' 'static inline int hv(void) { return 4; }' \
    'delete 0' continue quit
has 'n=4 3'
exit 0
