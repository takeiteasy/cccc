# cccc -r takes -W and -Werror, and refuses --max-errors on the command line.
. "$(dirname "$0")/lib.sh"

printf '%s\n' 'int f(void) { int unused; return 1; }' 'int g(void) { return 7; }' \
    'g()' >session

"$CCCC" repl -Wall <session >out.txt 2>err.txt || fail "-Wall exited $?"
grep -q "warning: unused variable 'unused'" err.txt || fail "-Wall: no warning"

"$CCCC" repl -Wall -Werror <session >out.txt 2>err.txt || fail "-Werror exited $?"
grep -q "error: unused variable 'unused'" err.txt || fail "-Werror: no error"
! grep -q 'generated' err.txt || fail "-Werror: error trailer"
grep -qxF '(int) 7' out.txt || fail "-Werror: the session did not carry on"

expect_fail "$CCCC" repl --max-errors=3
grep -qF -- '--repl cannot be combined with --max-errors' err.txt ||
    fail "--max-errors was not refused"

# A config file's max-errors does not stop the REPL.
mkdir -p home/cccc
echo 'max-errors = 3' >home/cccc/config.toml
unset CCCC_NO_CONFIG
XDG_CONFIG_HOME=$TMP/home expect_exit 0 "$CCCC" repl
