# cccc -g: breakpoint conditions and `return` expand the program's macros.
. "$(dirname "$0")/lib.sh"

cat >prog.c <<'C'
#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>
#define THREE 3
#define SQ(x) ((x) * (x))
[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(4); }
#define CT ct()
int main(void) {
    int sum = 0;
    for (int i = 0; i < 6; i++) {
        sum += i;
    }
    printf("sum=%d\n", sum);
    return 0;
}
C

# expect_stop COND I: `break 10 if COND` first stops with i == I.
expect_stop() {
    printf '%s\n' "break 10 if $1" continue 'print i' continue >session
    "$CCCC" debug prog.c <session >out.txt 2>err.txt || {
        cat out.txt err.txt >&2
        fail "'$1': -g exited $?"
    }
    for line in "i = (int) $2" 'sum=15'; do
        grep -qF "$line" out.txt || {
            cat out.txt err.txt >&2
            fail "'$1': missing '$line'"
        }
    done
}
expect_stop 'i == THREE' 3
expect_stop 'SQ(i) == 16' 4
expect_stop 'i == CT' 4

# expect_return CMDS...: the session CMDS, then `return THREE`, exits 3.
expect_return() {
    printf '%s\n' "$@" 'return THREE' continue >session
    "$CCCC" debug prog.c <session >out.txt 2>err.txt
    got=$?
    [ "$got" -eq 3 ] || {
        cat out.txt err.txt >&2
        fail "return THREE after '$*' exited $got"
    }
}
expect_return 'break 10' continue

# A directive in a condition fails it and leaves the macros alone.
expect_return 'break 10 if #define THREE 5' 'break 12' continue
grep -q 'error: expected an expression' err.txt || fail "the directive compiled"

# A condition sees its own file's macros, not the last file's.
cat >other.c <<'C'
#define THREE 5
int other(void) { return 0; }
C
sed 's/^int main/int other(void);\nint main/; s/return 0;/return other();/' \
    prog.c >two.c
printf '%s\n' 'break 11 if i == THREE' continue 'print i' continue >session
"$CCCC" debug two.c other.c <session >out.txt 2>err.txt || {
    cat out.txt err.txt >&2
    fail "two files: -g exited $?"
}
grep -qF 'i = (int) 3' out.txt || {
    cat out.txt err.txt >&2
    fail "the condition used another file's THREE"
}
exit 0
