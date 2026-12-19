# [commands] in .cccc.toml: `cccc NAME` runs a project cccc argv, and each
# command is a trust grant.
. "$(dirname "$0")/lib.sh"

mkdir -p home
CFG() { env -u CCCC_NO_CONFIG CCCC_CONFIG_NO_PROMPT=1 HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$@"; }

printf 'int main(int c, char **v) { return c == 2 && v[1][0] == 0x61 ? 42 : 7; }\n' >prog.c
cat >.cccc.toml <<'EOS'
[commands]
bench = "run prog.c -- 'a b'"
obj = "-c prog.c"
EOS

# Untrusted: the commands are ignored with a warning, and the word is a file.
expect_fail CFG "$CCCC" bench
grep -q "ignoring commands.bench=.*not trusted" err.txt || fail "untrusted command not reported"

expect_exit 0 CFG "$CCCC" --trust=.cccc.toml
expect_exit 42 CFG "$CCCC" bench
# Extra words follow the command's own.
expect_exit 7 CFG "$CCCC" bench -2

# A command need not start with a subcommand.
expect_exit 0 CFG "$CCCC" obj
[ -f prog.o ] || fail "command 'obj' wrote no object"

expect_exit 0 CFG "$CCCC" --show-config
grep -q "^command: bench = run prog.c" out.txt || fail "--show-config lists no command"

# Changing a command revokes the grant.
sed -i.bak 's/a b/c/' .cccc.toml
expect_fail CFG "$CCCC" bench
grep -q "not trusted\|changed since trusted" err.txt || fail "edited command still trusted"

# A command cannot take a subcommand's name.
printf '[commands]\nrun = "run prog.c"\n' >.cccc.toml
expect_fail CFG "$CCCC" prog.c
grep -q "would shadow" err.txt || fail "shadowing not rejected"

# `command` sets what a bare `cccc file.c` means.
rm -f .cccc.toml prog.o
printf 'int main(void) { return 42; }\n' >def.c
printf '#include <cccc/testing.h>\n[[cccc::test(return = 42)]] int t(void) { return 42; }\nint main(void) { return 42; }\n' >defsuite.c

# User config: no grant needed.
mkdir -p home/cccc
printf 'command = "run"\n' >home/cccc/config.toml
expect_exit 42 CFG "$CCCC" def.c
rm -f a.out
expect_exit 0 CFG "$CCCC" compile def.c
[ -x a.out ] || fail "compile ignored by the default command"
rm -f a.out
expect_exit 0 CFG "$CCCC" --testing defsuite.c
[ -e a.out ] && fail "bare --testing followed the default command"
expect_exit 0 CFG "$CCCC" --show-config
grep -q "^command: run" out.txt || fail "--show-config lists no default command"
expect_exit 0 env CCCC_NO_CONFIG=1 "$CCCC" def.c
[ -x a.out ] || fail "--no-config did not restore compile"
rm -f a.out

printf 'command = "build"\n' >home/cccc/config.toml
expect_fail CFG "$CCCC" def.c
grep -q "must be compile, run or debug" err.txt || fail "bad command not rejected"
rm home/cccc/config.toml

# Project file: a trust grant.
printf 'command = "run"\n' >.cccc.toml
expect_exit 0 CFG "$CCCC" def.c
grep -q "ignoring command=run.*not trusted" err.txt || fail "untrusted command not reported"
[ -x a.out ] || fail "untrusted command changed the default"
rm -f a.out
expect_exit 0 CFG "$CCCC" --trust=.cccc.toml
expect_exit 42 CFG "$CCCC" def.c
