# cccc -r runs the preprocessor, calls the standard library, and takes -I, -D,
# -S, --prelude and --prelude-std.
. "$(dirname "$0")/lib.sh"

mkdir inc
echo '#define FROM_INC 20' >inc/inc.h
echo 'static inline int mine(void) { return 7; }' >mine.h

# session ARGS...: run the lines of ./session through cccc -r.
session() {
    "$CCCC" -r "$@" <session >out.txt 2>err.txt || fail "-r $* exited $?"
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
session -S
grep -q 'undefined function: abs' err.txt || fail "-S still registered abs"

expect_exit 1 "$CCCC" -r --prelude missing.h
expect_fail "$CCCC" --prelude mine.h mine.h
grep -q 'require --repl' err.txt || fail "--prelude without --repl"

# Only the last expression of a line prints.
printf '%s\n' 'int v; v = 40; v + 1; v + 2' >session
session
expect_line '(int) 42'
if grep -qF '(int) 41' out.txt; then fail "an earlier expression printed"; fi
