# cccc -r runs the preprocessor, calls the standard library, and takes -I, -D,
# -ffreestanding, --prelude and --prelude-std.
. "$(dirname "$0")/lib.sh"

mkdir inc
echo '#define FROM_INC 20' >inc/inc.h
echo 'static inline int mine(void) { return 7; }' >mine.h

# session ARGS...: run the lines of ./session through cccc -r.
session() {
    "$CCCC" repl "$@" <session >out.txt 2>err.txt || fail "-r $* exited $?"
}
expect_line() {
    grep -qxF "$1" out.txt || {
        cat out.txt err.txt >&2
        fail "missing '$1'"
    }
}

printf '%s\n' 'int abs(int);' 'abs(-9)' '#include <inc.h>' 'FROM_INC + D' >session
session -I inc -D D=1
expect_line '(int) 9'
expect_line '(int) 21'

printf '%s\n' 'mine() + (int)strlen("ab")' 'abs(-5)' >session
session --prelude mine.h --prelude-std string.h --prelude '<stdlib.h>'
expect_line '(int) 9'
expect_line '(int) 5'

printf '%s\n' 'int abs(int);' 'abs(-9)' >session
session -ffreestanding
grep -q 'undefined function: abs' err.txt || fail "-ffreestanding still has abs"
printf '%s\n' '#include <stdlib.h>' 'abs(-5)' >session
session -ffreestanding
grep -q 'undefined function: abs' err.txt || fail "-ffreestanding still has an included abs"

printf '%s\n' 'extern int getpid(void);' 'getpid() > 0' >session
session -ffreestanding -lc
expect_line '(int) 1'
printf '%s\n' 'extern int no_such_symbol(void);' 'no_such_symbol()' '40 + 2' >session
session -ffreestanding -lc
grep -q 'undefined function: no_such_symbol' err.txt ||
    fail "-lc left an unknown extern unreported"
expect_line '(int) 42'

printf '%s\n' 'extern double cbrt(double);' '(int)cbrt(27.0)' >session
session -ffreestanding -lm
expect_line '(int) 3'

expect_exit 1 "$CCCC" repl --prelude missing.h
expect_exit 1 "$CCCC" repl -lno_such_library

# Only the last expression of a line prints.
printf '%s\n' 'int v; v = 40; v + 1; v + 2' >session
session
expect_line '(int) 42'
if grep -qF '(int) 41' out.txt; then fail "an earlier expression printed"; fi
