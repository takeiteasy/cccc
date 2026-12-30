# The first word may name a subcommand: compile, run, debug, build, repl; --testing runs the suite.
. "$(dirname "$0")/lib.sh"

cat >plain.c <<'EOS'
int main(int argc, char **argv) { return argc == 1 ? 42 : 7; }
EOS
cat >suite.c <<'EOS'
#include <cccc/testing.h>
[[cccc::test(return = 42)]] int t_pass(void) { return 42; }
int main(void) { return 0; }
EOS
cat >fail.c <<'EOS'
#include <cccc/testing.h>
[[cccc::test(return = 999)]] int t_fail(void) { return 1; }
int main(void) { return 0; }
EOS
cat >build.c <<'EOS'
int main(void) { return 0; }
EOS

expect_exit 42 "$CCCC" run plain.c
expect_exit 7 "$CCCC" run plain.c -- extra
expect_exit 0 "$CCCC" --testing suite.c
expect_exit 1 "$CCCC" --testing fail.c
expect_exit 0 "$CCCC" build build.c
expect_exit 42 "$CCCC" debug plain.c
expect_fail "$CCCC" run
grep -q "no input files" err.txt || fail "run without a file: no diagnostic"

# The REPL needs no input file.
printf '1 + 1\n' | "$CCCC" repl >out.txt 2>err.txt || fail "repl failed"
grep -q "(int) 2" out.txt || fail "repl did not evaluate"

# Config options still apply after the subcommand is taken off.
printf 'std = "c89"\n' >.cccc.toml
printf 'int main(void) { int x = 1; for (int i = 0; i < 1; i++) x++; return 42; }\n' >c99.c
expect_fail env -u CCCC_NO_CONFIG "$CCCC" run c99.c

# run is the VM and nothing else; -d and -j belong to it.
for opt in -c --emit=lowered --emit=preprocessed --emit=expanded --emit=tokens --emit=ast --emit=decls; do
    expect_fail "$CCCC" run "$opt" plain.c
    grep -q "cccc run" err.txt || fail "run $opt: no diagnostic naming cccc run"
done
expect_exit 0 "$CCCC" run -d plain.c
expect_exit 42 "$CCCC" run -j plain.c
expect_exit 0 "$CCCC" --testing --list-tests suite.c

# Test options need --testing; -r/--repl is gone.
expect_fail "$CCCC" run --fail-fast plain.c
grep -q "needs --testing" err.txt || fail "--fail-fast under run: no diagnostic"
expect_exit 0 "$CCCC" --testing --fail-fast suite.c
expect_fail "$CCCC" -r
expect_fail "$CCCC" test suite.c

# --testing with another mode gates it: the suite runs first and a failure
# stops the mode before it starts.
cat >guard.c <<'EOS'
#include <cccc/testing.h>
#include <stdio.h>
[[cccc::test(return = 42)]] int t_pass(void) { return 42; }
int main(void) { puts("main ran"); return 42; }
EOS
sed 's/return = 42)\]\] int t_pass(void) { return 42/return = 999)]] int t_pass(void) { return 1/' guard.c >guardfail.c
expect_exit 42 "$CCCC" run --testing guard.c
grep -q "main ran" out.txt || fail "run --testing: main did not run"
expect_exit 1 "$CCCC" run --testing guardfail.c
grep -q "main ran" out.txt && fail "run --testing: main ran after a failing test"
expect_exit 0 "$CCCC" --testing guard.c -o gated
[ -x gated ] || fail "--testing -o: no executable"
rm -f gated
expect_exit 1 "$CCCC" --testing guardfail.c -o gated
[ -e gated ] && fail "--testing -o: built after a failing test"
cat >gated_build.c <<'EOS'
#include <cccc/building.h>
#include <cccc/testing.h>
[[cccc::test(return = 42)]] int t_pass(void) { return 42; }
@build("default")
BuildTarget *one(Builder *b) { return RunCustom(b, "one", "echo ran-one"); }
EOS
expect_exit 0 "$CCCC" build --testing gated_build.c
grep -q ran-one out.txt || fail "build --testing: the target did not run"
expect_fail "$CCCC" repl --testing

# compile is a bare cccc by name; compile --testing tests, then builds ./a.out.
rm -f a.out
expect_exit 0 "$CCCC" --testing guard.c
[ -e a.out ] && fail "bare --testing: built an executable"
expect_exit 0 "$CCCC" compile --testing guard.c
[ -x a.out ] || fail "compile --testing: no a.out"
rm -f a.out
expect_exit 1 "$CCCC" compile --testing guardfail.c
[ -e a.out ] && fail "compile --testing: built after a failing test"
expect_exit 0 "$CCCC" compile plain.c -o plain_c
[ -x plain_c ] || fail "compile: no executable"
expect_exit 0 "$CCCC" compile --emit=preprocessed plain.c

# VM-only options belong to run; a bare compile names it.
for opt in -2 --safety=bounds -fno-vm-heap -fthread-safety -ftrap-fp-divzero --vm-profile -d --watch; do
    expect_fail "$CCCC" "$opt" plain.c
    grep -q "use cccc run" err.txt || fail "bare $opt: no diagnostic naming cccc run"
done

# --emit=decls ends on types that refer to themselves, and lists each once.
cat >linked.c <<'EOS'
struct P { struct P *next; const struct P *prev; int (*cmp)(struct P *); };
struct A { struct B *b; };
struct B { struct A *a; };
union U { union U *next; int n; };
struct P *f(struct A *a, union U *u) { return 0; }
EOS
expect_exit 0 "$CCCC" --emit=decls linked.c
python3 -I - out.txt <<'EOS' || fail "--emit=decls: linked types"
import json, sys
decls = json.load(open(sys.argv[1]))
assert sorted(s["name"] for s in decls["structs"]) == ["A", "B", "P"]
assert [u["name"] for u in decls["unions"]] == ["U"]
p = next(s for s in decls["structs"] if s["name"] == "P")
assert [m["name"] for m in p["members"]] == ["next", "prev", "cmp"]
assert p["members"][0]["type"]["base"]["name"] == "P"
EOS
