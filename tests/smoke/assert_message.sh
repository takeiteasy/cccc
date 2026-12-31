# A failed assert writes the place and the expression to stderr, in the VM and
# in native builds, and <assert.h> brings in no other header.
. "$(dirname "$0")/lib.sh"

cat >a.c <<'EOS'
#include <assert.h>
static void check(int x) {
    assert(x % 5 == 1 && "%s");
}
int main(void) {
    check(2);
}
EOS
msg="a.c:3: check: Assertion 'x % 5 == 1 && \"%s\"' failed."

expect_exit 134 "$CCCC" run a.c
[ ! -s out.txt ] || fail "the message is on stdout"
grep -qxF "$msg" err.txt || fail "VM: $(cat err.txt)"

expect_exit 0 "$CCCC" a.c -o a
expect_exit 134 ./a
[ ! -s out.txt ] || fail "the native message is on stdout"
grep -qxF "$msg" err.txt || fail "native: $(cat err.txt)"

printf '#include <assert.h>\nint main(void) { printf("x"); abort(); }\n' >b.c
expect_fail "$CCCC" run b.c
grep -q "undeclared function 'printf'" err.txt || fail "stdio.h came along"
grep -q "undeclared function 'abort'" err.txt || fail "stdlib.h came along"

# The helper checks its arguments like any function called in comptime code.
cat >c.c <<'EOS'
#include <cccc/reflection.h>
#pragma cccc comptime include <assert.h>
@comptime void f(void) { __cccc_assert_fail((char *)16, "a", 1, "b"); }
f();
int main(void) { return 42; }
EOS
expect_exit 1 "$CCCC" run c.c
