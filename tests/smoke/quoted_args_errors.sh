# `$1` in quoted code is checked as the argument written in its place.
. "$(dirname "$0")/lib.sh"

# refuses MESSAGE TEMPLATE ARGUMENT
refuses() {
    cat >refused.c <<EOF
#include <cccc/reflection.h>
#pragma cccc comptime begin
@comptime Node *M(Node *v) { return Quote("$2", v); }
#pragma cccc comptime end
static int take(int *p) { return p == 0; }
struct S { int b : 4; } s;
int main(void) { int x = 1; const int c = 1; (void)x; (void)c; (void)take; return (int)M($3); }
EOF
    expect_exit 1 "$CCCC" run refused.c
    grep -qF -- "$1" err.txt || fail "expected '$1' for: $2 with $3
$(cat err.txt)"
}

refuses "cannot take address of bitfield" '*&($1)' 's.b'
refuses "cannot take the address of an rvalue" '*&$1' '1'
refuses "cannot take the address of an rvalue" '*&($1)' 'x + 1'
refuses "expression is not assignable" '++$1' 'x + 1'
refuses "cannot assign to const-qualified variable" '$1 = 3' 'c'
refuses "cannot write to a string literal" '$1 = 3' '"abc"[0]'
refuses "cannot write to a string literal" '++$1' '"abc"[0]'
refuses "cannot apply 'sizeof' to a bitfield" 'sizeof($1)' 's.b'
refuses "cannot apply 'typeof' to a bitfield" '({ typeof($1) t = 1; t; })' 's.b'
refuses "incompatible integer to pointer conversion" 'take($1)' '1'
refuses "used twice and needs a copy: CopyNode cannot copy BLOCK (static local" \
    '$1 + $1' '({ static int z; for (;;) if (z++ > 2) break; z; })'
refuses "used twice and needs a copy: CopyNode cannot copy BLOCK_LITERAL" \
    '$1 + $1' '({ int q = 0; while (q < 3) q += (^{ return x; })(); q; })'
refuses "used in a block and needs a copy: CopyNode cannot copy BLOCK_LITERAL" \
    '(^{ return $1; })()' '(^{ return x; })()'
