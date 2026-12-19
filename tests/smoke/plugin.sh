# --plugin loads a comptime add-on; --plugin-opt reaches it through
# PluginOption.
. "$(dirname "$0")/lib.sh"

mkdir -p libs
cat >libs/pick.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <string.h>

[[cccc::comptime]] Node *pick_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "main") != 0)
        return NULL;
    const char *v = PluginOption("pick");
    if (v && !strcmp(v, "a"))
        return Quote("{ return 42; }");
    return Quote("{ return 7; }");
}

[[cccc::comptime]] void register_pick(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(pick_pass));
}
register_pick();
EOS
printf 'int main(void) { return 0; }\n' >prog.c

expect_exit 0 "$CCCC" run prog.c
expect_exit 7 "$CCCC" run --plugin=libs/pick.c prog.c
expect_exit 42 "$CCCC" run --plugin=libs/pick.c --plugin-opt=pick=a prog.c
expect_exit 7 "$CCCC" run --plugin=libs/pick.c --plugin-opt=pick=a --plugin-opt=pick=b prog.c

# A bare name is looked up as NAME.c in the -I directories.
expect_exit 42 "$CCCC" run -Ilibs --plugin=pick --plugin-opt=pick=a prog.c

# The plugin builds into a native program too, and is not an input.
expect_exit 0 "$CCCC" --plugin=libs/pick.c --plugin-opt=pick=a prog.c
expect_exit 42 ./a.out
expect_exit 0 "$CCCC" -c --plugin=libs/pick.c prog.c
[ -f prog.o ] || fail "-c named the object after the plugin"

expect_fail "$CCCC" run --plugin=nosuch prog.c
grep -q "plugin 'nosuch' not found" err.txt || fail "no diagnostic for a missing plugin"
expect_fail "$CCCC" run --plugin-opt=novalue prog.c
grep -q "key=value" err.txt || fail "no diagnostic for a malformed --plugin-opt"

# A project config grants --plugin only when trusted; plugin-opt needs no grant.
mkdir -p home
printf 'plugin-opt = "pick=a"\n' >.cccc.toml
expect_exit 42 env -u CCCC_NO_CONFIG HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$CCCC" run --plugin=libs/pick.c prog.c
printf 'plugin = "libs/pick.c"\n' >.cccc.toml
expect_exit 0 env -u CCCC_NO_CONFIG HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$CCCC" run prog.c
grep -q "ignoring plugin=.*not trusted" err.txt || fail "untrusted plugin not reported"
expect_exit 0 env -u CCCC_NO_CONFIG HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$CCCC" --trust=.cccc.toml
expect_exit 7 env -u CCCC_NO_CONFIG HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$CCCC" run prog.c
printf 'plugin-opt = ["x=1", "pick=a"]\n' >.cccc.toml
expect_exit 42 env -u CCCC_NO_CONFIG HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home" "$CCCC" run --plugin=libs/pick.c prog.c
