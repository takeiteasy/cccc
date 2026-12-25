# `--testing` with another mode compiles the file twice, for the suite and for
# the mode; each warning is shown once.
. "$(dirname "$0")/lib.sh"

cat >w.c <<'EOS'
#include <cccc/reflection.h>
#include <cccc/testing.h>
#warning directive
#define UNUSED int unused
[[cccc::comptime]] Node *note(Obj *fn) {
    if (strcmp(ObjName(fn), "f") == 0)
        MacroUserWarningAt(NULL, "no location");
    return NULL;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(note));
}
install();
int f(int c) { UNUSED; if (c) return 1; }
#ifndef __CCCC_TEST_MODE__
#warning outside the tests
#endif
[[cccc::test(return = 1)]] int t(void) { return f(1); }
int main(void) { return 42; }
EOS

# count N PATTERN: PATTERN is on exactly N lines of err.txt.
count() {
    got=$(grep -c -e "$2" err.txt)
    [ "$got" -eq "$1" ] || { cat err.txt >&2; fail "$got of '$2', expected $1"; }
}

check() {
    count 1 'warning: directive'
    count 1 "warning: unused variable 'unused'"
    count 1 'reaches end of non-void'
    count 1 'warning: outside the tests'
    count 1 'no location'
}

W="-Wall"
expect_exit 42 "$CCCC" run --testing $W w.c
check
# The preprocessor's and the parser's, then what only the run has.
count 3 'generated\.'
expect_exit 0 "$CCCC" --testing $W w.c -o w
check
printf 'run\nquit\n' | "$CCCC" debug --testing $W w.c >out.txt 2>err.txt
check

expect_exit 42 "$CCCC" run --testing --json $W w.c
count 1 '"message":"directive"'
count 1 '"message":"outside the tests"'
count 1 "unused variable 'unused'"

# Nothing new in the run: no summary of its own.
sed '/^#ifndef/,/^#endif/d' w.c >same.c
expect_exit 42 "$CCCC" run --testing $W same.c
count 2 'generated\.'
