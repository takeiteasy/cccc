# cccc debug: names that several files share resolve in the paused function's.
. "$(dirname "$0")/lib.sh"

# session "FILES" LINE...: debugs FILES with the lines as input.
session() {
    files=$1
    shift
    printf '%s\n' "$@" >session
    # shellcheck disable=SC2086
    "$CCCC" debug $files <session >out.txt 2>&1 || true
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
# hits TEXT N: TEXT is on N lines.
hits() {
    n=$(grep -cF -- "$1" out.txt || true)
    [ "$n" = "$2" ] || { cat out.txt >&2; fail "'$1' on $n lines, not $2"; }
}

cat >a.c <<'EOF'
typedef struct { int first; int a; } shape;
extern int shared;
static int secret = 7;
static shape box = {1, 2};
static int val(void) {
    return secret;
}
int b_total(void);
int a_only(void) {
    int r = val();
    return r + shared + box.a;
}
int main(void) {
    int n = a_only();
    n += b_total();
    return n - 71;
}
EOF
cat >b.c <<'EOF'
typedef struct { char pad[8]; int a; } shape;
int shared = 3;
static int secret = 100;
static int lone = 5;
static shape box = {{0}, 1};
static int val(void) {
    return secret;
}
int b_total(void) {
    int r = val();
    return r + box.a;
}
EOF
cat >c.c <<'EOF'
static int lone = 6;
static int only_c = 9;
int c_unused(void) { return lone + only_c; }
EOF

for files in "a.c b.c" "b.c a.c"; do
    # A static, a type and a function of a.c, and b.c's external `shared`.
    session "$files" 'break val' \
        'break 11 if secret == 7 && ((shape *)&box)->a == 2 && shared == 3' \
        continue bt 'print secret' continue 'print secret' 'print box' \
        'print shared' quit
    has 'val (at entry) at a.c:6'
    has 'return r + shared + box.a;'
    hits 'secret = (int) 7' 2
    has 'first = 1'
    has 'shared = (int) 3'

    session "$files" 'break b.c:val' continue bt 'print secret' \
        'print box' 'break 11 if secret == 100' continue \
        'print secret' quit
    has 'val (at entry) at b.c:7'
    hits 'secret = (int) 100' 2
    has 'pad'

    session "$files" 'break b.c:val' 'break b.c:11' continue \
        'return secret - 58' continue 'print r' quit
    has 'r = (int) 42'

    session "$files" 'break b.c:nope' 'break nope.c:val' quit
    has "Function 'b.c:nope' not found"
    has "File 'nope.c' not found"
done

# Neither static is in a.c.
session 'a.c b.c c.c' 'break a_only' continue 'print lone' 'watch lone' \
    'print only_c' 'break c.c:lone' quit
hits "several files define a static 'lone'" 2
has 'only_c = (int) 9'
session 'a.c b.c c.c' 'break a_only' continue 'break 11 if lone == 6' continue \
    quit
hits 'Breakpoint hit' 1

# A name of hex digits is a name first, and a struct is no int.
session 'a.c b.c' 'break a_only' continue 'watch bad' 'return box' quit
has "Unable to resolve watch expression 'bad'"
has 'value has the wrong type to return'
session 'a.c b.c' 'break a_only' continue 'watch box' quit
has 'Watchpoint #0 (write) set'

exit 0
