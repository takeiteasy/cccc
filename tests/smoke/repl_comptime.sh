# cccc -r defines and calls comptime functions.
. "$(dirname "$0")/lib.sh"

cat >ct.h <<'H'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] Node *from_header(void) { return MakeStringLiteral("hi"); }
H
cat >session <<'C'
#include "ct.h"
from_header()
[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(41); }
:type ct()
int g = ct();
g + 1
:type [[cccc::comptime]] Node *no(void) { return 0; }
no()
C
"$CCCC" repl <session >out.txt 2>err.txt || fail "-r exited $?"
for line in '(char[3]) "hi"' '=> long' '(int) 42'; do
    grep -qxF "$line" out.txt || {
        cat out.txt err.txt >&2
        fail "missing '$line'"
    }
done
grep -q 'note:\|reload' out.txt err.txt && fail "a reload message in a session"
grep -q ':type takes an expression' err.txt || fail ":type took a definition"
grep -q "undeclared function 'no'" err.txt || fail ":type kept a definition"

# A variable declared before any comptime function.
printf '%s\n' '#pragma cccc comptime include <cccc/reflection.h>' \
    '[[cccc::comptime]] int knob = 5;' \
    '[[cccc::comptime]] Node *rd(void) { return MakeIntLiteral(knob); }' \
    'rd()' >session
"$CCCC" repl <session >out.txt 2>err.txt || fail "-r exited $?"
grep -qxF '(long) 5' out.txt || fail "a variable declared first"

printf '%s\n' '#pragma cccc comptime include <cccc/reflection.h>' \
    '[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(1); }' >session
"$CCCC" repl -fno-comptime <session >out.txt 2>err.txt || fail "repl -fno-comptime exited $?"
