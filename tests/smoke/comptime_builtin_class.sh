# A comptime builtin outside the safe class is denied until it is granted.
. "$(dirname "$0")/lib.sh"

cat >a.c <<'END'
#include <cccc/driver.h>
#include <cccc/reflection.h>
[[cccc::comptime]] Node *run(void) {
    const char *argv[] = {"true", 0};
    Spawn(argv, 1, 0);
    return MakeIntLiteral(Spawn(argv, 1, 0) + 42);
}
int main(void) { return run(); }
END
expect_fail "$CCCC" run a.c
grep -q "'__builtin_spawn' denied (class process)" err.txt || fail "wrong error"
expect_exit 42 "$CCCC" run --comptime-allow=process a.c
