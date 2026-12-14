# The first word may name a subcommand: run, test, debug, build, repl.
. "$(dirname "$0")/lib.sh"

cat >plain.c <<'EOS'
int main(int argc, char **argv) { return argc == 1 ? 42 : 7; }
EOS
cat >suite.c <<'EOS'
[[cccc::test(return = 42)]] int t_pass(void) { return 42; }
int main(void) { return 0; }
EOS
cat >fail.c <<'EOS'
[[cccc::test(return = 999)]] int t_fail(void) { return 1; }
int main(void) { return 0; }
EOS
cat >build.c <<'EOS'
[[cccc::build]]
int build_main(Builder *ctx) { return 0; }
int main(void) { return 42; }
EOS

expect_exit 42 "$CCCC" run plain.c
expect_exit 7 "$CCCC" run plain.c -- extra
expect_exit 0 "$CCCC" test suite.c
expect_exit 1 "$CCCC" test fail.c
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
for opt in -c --lowered -E -m -p --ast -J --build; do
    expect_fail "$CCCC" run "$opt" plain.c
    grep -q "cccc run" err.txt || fail "run $opt: no diagnostic naming cccc run"
done
expect_exit 0 "$CCCC" run -d plain.c
expect_exit 42 "$CCCC" run -j plain.c
expect_exit 0 "$CCCC" test --list-tests suite.c

# Test options belong to test; -t/--testing and -r/--repl are gone.
expect_fail "$CCCC" run --fail-fast plain.c
grep -q "option of cccc test" err.txt || fail "--fail-fast under run: no diagnostic"
expect_exit 0 "$CCCC" test --fail-fast suite.c
expect_fail "$CCCC" --testing suite.c
expect_fail "$CCCC" -r
expect_fail "$CCCC" test -c suite.c
grep -q "builds nothing" err.txt || fail "test -c: no diagnostic"
expect_fail "$CCCC" test --build suite.c
grep -q "cannot be combined with cccc test" err.txt || fail "test --build: no diagnostic"

# VM-only options belong to run; a bare compile names it.
for opt in -2 --safety=bounds -V -T --trap-fp-divzero --vm-profile -d --watch; do
    expect_fail "$CCCC" "$opt" plain.c
    grep -q "use cccc run" err.txt || fail "bare $opt: no diagnostic naming cccc run"
done
