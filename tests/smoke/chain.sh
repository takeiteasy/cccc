# `cccc test x.c run y.c` runs the commands in order and stops at the first
# failure.
. "$(dirname "$0")/lib.sh"

mkdir -p home
CFG() { env -u CCCC_NO_CONFIG CCCC_CONFIG_NO_PROMPT=1 HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$@"; }

cat >plain.c <<'EOS'
int main(int argc, char **argv) { return argc == 1 ? 42 : 7; }
EOS
cat >mark.c <<'EOS'
#include <stdio.h>
int main(void) { FILE *f = fopen("ran", "w"); fclose(f); return 0; }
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
EOS

# The last command's status is the chain's.
expect_exit 42 "$CCCC" test suite.c run plain.c
expect_exit 7 "$CCCC" test suite.c run plain.c -- extra
expect_exit 0 "$CCCC" test suite.c test suite.c test suite.c

# The first failure stops the chain.
rm -f ran
expect_exit 1 "$CCCC" test fail.c run mark.c
[ ! -e ran ] || fail "a command ran after a failure"
expect_exit 0 "$CCCC" test suite.c run mark.c
[ -e ran ] || fail "the second command did not run"

# build takes the rest of the line.
expect_exit 0 "$CCCC" test suite.c build build.c
expect_exit 1 "$CCCC" test fail.c build build.c

# Words after -- and option values are not commands.
expect_exit 7 "$CCCC" run plain.c -- test
mkdir -p test
expect_exit 42 "$CCCC" run -I test plain.c

# ./name is a file.
cp plain.c run
expect_exit 42 "$CCCC" run ./run
expect_fail "$CCCC" run run
grep -q "no input files" err.txt || fail "run run: second command not started"

# A project command chains too.
printf '[commands]\ngo = "run plain.c"\n' >.cccc.toml
expect_fail CFG "$CCCC" test suite.c go
expect_exit 0 CFG "$CCCC" --trust=.cccc.toml
expect_exit 42 CFG "$CCCC" test suite.c go
