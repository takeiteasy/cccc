# Reload and `fix` in a program with comptime passes.
. "$(dirname "$0")/lib.sh"

# session FILES COMMANDS CODE NAME
session() {
    printf '%s\n' "break stop" "continue" "$2" "continue" "quit" |
        "$CCCC" debug $1 >out.txt 2>&1
    got=$?
    [ $got -eq $3 ] || { cat out.txt >&2; fail "$4: exit $got, expected $3"; }
}

# A failing pass refuses the reload, and leaves the lookup usable.
cat >deny.c <<'END'
#include <cccc/reflection.h>
#include <string.h>
[[cccc::comptime]] void deny(Obj *fn) {
    if (!strcmp(ObjName(fn), "denied"))
        MacroErrorAt(0, "denied");
}
[[cccc::comptime]] void install_deny(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(deny));
}
install_deny();
END
cat >d.c <<'END'
int value_hooked(void) { return 1; }
END
cp d.c d.orig
{ cat d.orig; echo 'int denied(void) { return 0; }'; } >d.new
sed -i.bak 's/return 1;/return 2;/' d.new
cat >e.c <<'END'
#include <stdlib.h>
int value_hooked(void);
static void stop(void) {}
int main(void) {
    system("cp d.new d.c");
    stop();
    return value_hooked();
}
END
session "deny.c d.c e.c" "reload d.c" 1 "a refused reload"
grep -q "denied" out.txt || { cat out.txt >&2; fail "no pass error"; }
grep -q "reloaded d.c" out.txt && { cat out.txt >&2; fail "a failed pass was accepted"; }

cp d.orig d.c
