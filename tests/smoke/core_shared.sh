# The core as a shared library (`make shared`, `core_lib_shared`): a host loads
# it by path, and it exports what cccc.h declares, no more and no less.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

cd "$ROOT" || exit 2
"$CCCC" build build.c core_lib_shared core_shared_check --out-dir="$TMP/out" \
    >"$TMP/build.txt" 2>&1 ||
    { cat "$TMP/build.txt" >&2; fail "shared library did not build"; }
lib=$(find "$TMP/out" -name 'libcccc_core.dylib' -o -name 'libcccc_core.so' |
    head -1)
[ -n "$lib" ] || fail "no shared library"

case $(uname) in
    Darwin) nm -gU "$lib" ;;
    *) nm -D --defined-only "$lib" ;;
esac >"$TMP/nm.txt" || fail "cannot read the library's symbols"
awk 'NF > 2 { print $3 }' "$TMP/nm.txt" | sed 's/^_//' | sort -u \
    >"$TMP/exported.txt"
sed -nE 's/^[A-Za-z].*[ *](cc_[a-z0-9_]+)\(.*/\1/p' src/core/cccc.h | sort -u \
    >"$TMP/declared.txt"
diff "$TMP/declared.txt" "$TMP/exported.txt" >&2 ||
    fail "exported names (>) differ from cccc.h (<)"

bin=$(find "$TMP/out" -name core_shared_check -type f | head -1)
[ -n "$bin" ] || fail "no core_shared_check binary"
"$bin" "$lib" >"$TMP/run.txt" 2>&1 ||
    { cat "$TMP/run.txt" >&2; fail "core_shared_check failed"; }
exit 0
