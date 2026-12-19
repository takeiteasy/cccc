# A host compiler that hangs on the -std probe is killed with its process
# group after the probe's timeout, and the build goes on with the next rung.
. "$(dirname "$0")/lib.sh"

SLEEPER=
cleanup() {
    [ -n "$SLEEPER" ] && kill "$SLEEPER" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

cat >hang.sh <<EOS
#!/bin/sh
if [ ! -e "$TMP/hung" ]; then
    : > "$TMP/hung"
    sleep 600 &
    echo \$! > "$TMP/sleep.pid"
    wait
fi
exec cc "\$@"
EOS
chmod +x hang.sh
echo 'int main(void) { return 42; }' >x.c

CCCC_NATIVE_CC="$TMP/hang.sh" expect_exit 0 "$CCCC" -o x x.c
SLEEPER=$(cat sleep.pid 2>/dev/null)
[ -n "$SLEEPER" ] || fail "the host compiler never hung"
! kill -0 "$SLEEPER" 2>/dev/null || fail "the probe's child survived the timeout"
SLEEPER=
./x
[ $? -eq 42 ] || fail "the built program did not return 42"
exit 0
