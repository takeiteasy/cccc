# cccc -g: a breakpoint condition calls a comptime function.
. "$(dirname "$0")/lib.sh"

cat >prog.c <<'C'
#pragma cccc comptime include <cccc/reflection.h>
#include <stdio.h>
[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(3); }

int main(void) {
    int sum = 0;
    for (int i = 0; i < 6; i++) {
        sum += i;
    }
    printf("sum=%d\n", sum);
    return 0;
}
C
printf '%s\n' 'break 8 if i == ct()' continue 'print i' continue >session
"$CCCC" debug prog.c <session >out.txt 2>err.txt || {
    cat out.txt err.txt >&2
    fail "-g exited $?"
}
for line in 'i = (int) 3' 'sum=15'; do
    grep -qF "$line" out.txt || {
        cat out.txt err.txt >&2
        fail "missing '$line'"
    }
done
grep -q 'failed to compile' out.txt err.txt && fail "the condition did not compile"

# `return` takes a comptime value too.
printf '%s\n' 'break 8' continue 'return ct()' continue >session
"$CCCC" debug prog.c <session >out.txt 2>err.txt
got=$?
[ "$got" -eq 3 ] || {
    cat out.txt err.txt >&2
    fail "return ct() exited $got"
}
exit 0
