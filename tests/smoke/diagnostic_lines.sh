# Diagnostics from the preprocessor name the line and file that parse errors
# do: after `#line`, for `_Pragma`, and for a file the REPL loads.
. "$(dirname "$0")/lib.sh"

# says TEXT: err.txt has the line.
says() {
    grep -qF -- "$1" err.txt || {
        cat err.txt >&2
        fail "no '$1'"
    }
}

# rejects FILE TEXT: compiling FILE fails and says TEXT.
rejects() {
    expect_fail "$CCCC" run "$1"
    says "$2"
}

printf 'int a;\n#line 100 "foo.y"\n#error boo\n' >named.c
rejects named.c 'foo.y:100: #error boo'
printf 'int a;\n#line 100\n#include "nope.h"\n' >plain.c
rejects plain.c 'plain.c:100: #include "nope.h"'
printf '#error first\n#line 100 "foo.y"\n' >before.c
rejects before.c 'before.c:1: #error first'
printf '#line 9 "a.y"\n#line 20 "b.y"\nint a = b;\n' >twice.c
rejects twice.c 'b.y:20: int a = b;'
printf '#if 1\n#line 90 "k.y"\nint a;\n' >open.c
rejects open.c 'open.c:1: #if 1'
printf 'int a;\n\n_Pragma("cccc bogus")\n' >op.c
rejects op.c 'op.c:3: _Pragma("cccc bogus")'
printf '#define P _Pragma("cccc bogus")\n\n#line 40\nP\n' >macro_op.c
rejects macro_op.c 'macro_op.c:40: P'

cat >blocks.c <<'C'
#if 1
#line 7 "k.y"
#endif
#pragma cccc comptime begin
#line 90 "k.y"
enum { K = 42 };
#pragma cccc comptime end
#include <cccc/reflection.h>
[[cccc::comptime]] Node *value(void) { return MakeIntLiteral(K); }
int main(void) { return value(); }
C
expect_exit 42 "$CCCC" run blocks.c

cat >load.c <<'C'
int one;
int two;
#pragma cccc comptime end
#include "nope.h"
#error boo
#if 1 +
#endif
#define F(a) a
int nine = F(1, 2);
#line oops
#warning eleven
int line = __LINE__;
C
printf ':load load.c\nline\n#include <stddef.h>\n' >session
"$CCCC" repl -Wall <session >out.txt 2>err.txt || fail "the REPL exited $?"
for at in 3 4 5 6 9 10 11; do
    says "load.c:$at: "
done
grep -qxF '(int) 12' out.txt || fail "__LINE__ is not the file's line"
! grep -q 'extra tokens' err.txt || fail "a directive ending the input warned"
exit 0
