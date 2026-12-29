# examples/embed_main.c builds against the core library and the public headers only,
# and compiles, calls and registers through them.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

cd "$ROOT" || exit 2
"$CCCC" build build.c embed_example --out-dir="$TMP/out" >"$TMP/build.txt" 2>&1 ||
    { cat "$TMP/build.txt" >&2; fail "embed_example did not build"; }
bin=$(find "$TMP/out" -name embed_example -type f | head -1)
[ -n "$bin" ] || fail "no embed_example binary"
"$bin" examples/embed_script.c >"$TMP/run.txt" 2>&1 || { cat "$TMP/run.txt" >&2; fail "embed_example failed"; }
grep -q "host: bob scored 91.0" "$TMP/run.txt" || fail "host function not called"
grep -q "host: average 85.50" "$TMP/run.txt" || fail "guest average wrong"
exit 0
