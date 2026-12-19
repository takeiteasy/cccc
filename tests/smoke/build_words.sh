# The words after the build file are targets and build options.
. "$(dirname "$0")/lib.sh"

cat >build.c <<'EOS'
#include <cccc/building.h>
@build("default")
BuildTarget *one(Builder *b) { return RunCustom(b, "one", "echo ran-one"); }
@build
BuildTarget *two(Builder *b) { return RunCustom(b, "two", "echo ran-two"); }
EOS

out=$("$CCCC" build build.c 2>&1) || fail "default build failed"
echo "$out" | grep -q ran-one || fail "default target did not run"
echo "$out" | grep -q ran-two && fail "non-default target ran"

"$CCCC" build build.c two 2>&1 | grep -q ran-two || fail "named target did not run"
"$CCCC" build build.c --target=two 2>&1 | grep -q ran-two || fail "--target did not run"
"$CCCC" build build.c --build-target=two >/dev/null 2>&1 && fail "--build-target accepted"
"$CCCC" --build build.c >/dev/null 2>&1 && fail "--build accepted"

"$CCCC" build build.c --list | grep -q two || fail "--list"
expect_exit 0 "$CCCC" build build.c -j2 -k -q
expect_exit 0 "$CCCC" build build.c -j 2 --out-dir=out two
expect_fail "$CCCC" build build.c --bogus
expect_fail "$CCCC" build build.c -j0

# TestStep runs `cccc --testing` per file under an aggregate target.
cat >suite.c <<'EOS'
#include <cccc/testing.h>
[[cccc::test(return = 42)]] int t_pass(void) { return 42; }
EOS
cat >gate.c <<'EOS'
#include <cccc/building.h>
@build("default")
BuildTarget *gate(Builder *b) { return TestStep(b, "tests", "suite.c", ""); }
EOS
"$CCCC" build gate.c 2>&1 | grep -q "ok 1" || fail "TestStep did not run the suite"
