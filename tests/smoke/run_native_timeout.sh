# RunNative with a timeout_ms stops a host compiler that hangs: status 137,
# the compiler's whole process group is killed, and the compile goes on. The
# fake compiler hangs only on the `-o out` build; the host-standard probe and
# the final program's own build go to the real cc.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

SLEEPER=
cleanup() {
    [ -n "$SLEEPER" ] && kill "$SLEEPER" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

cat >hang.sh <<EOS
#!/bin/sh
case " \$* " in *" -o out "*) ;; *) exec cc "\$@" ;; esac
sleep 600 &
echo \$! > "$TMP/sleep.pid"
wait
EOS
chmod +x hang.sh

cat >t.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <cccc/driver.h>

[[cccc::comptime]] Node *build_hangs(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "u.c", "int main(void) { return 0; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    RunOptions o = {0};
    o.timeout_ms = 3000; // time for a slow machine to start hang.sh
    int rc = RunNative(p, "out", &o);
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

static const int status = build_hangs();

int main(void) { return status == 137 ? 42 : 1; }
EOS

CCCC_NATIVE_CC="$TMP/hang.sh" expect_exit 42 "$CCCC" run -I"$ROOT/include" --comptime-allow=fs,process t.c
SLEEPER=$(cat sleep.pid 2>/dev/null)
[ -n "$SLEEPER" ] || fail "the host compiler never started"

i=0
while kill -0 "$SLEEPER" 2>/dev/null; do
    i=$((i + 1))
    [ "$i" -lt 50 ] || fail "the compiler's child survived the timeout"
    sleep 0.1
done
SLEEPER=
exit 0
