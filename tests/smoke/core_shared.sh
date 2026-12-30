# The core as a shared library (`make shared`, `core_lib_shared`): a host loads
# it by path, and it exports what cccc.h declares, no more and no less.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

cd "$ROOT" || exit 2
check() { # target
    OUT="$TMP/$1"
    "$CCCC" build build.c "$1" core_shared_check --out-dir="$OUT" \
        >"$TMP/build.txt" 2>&1 ||
        { cat "$TMP/build.txt" >&2; fail "$1 did not build"; }
    lib=$(find "$OUT" -name 'libcccc_core.dylib' -o -name 'libcccc_core.so' |
        head -1)
    [ -n "$lib" ] || fail "no shared library"

    case $(uname) in
        Darwin) nm -gU "$lib" ;;
        *) nm -D --defined-only "$lib" ;;
    esac >"$TMP/nm.txt" || fail "cannot read the library's symbols"
    awk 'NF > 2 { print $3 }' "$TMP/nm.txt" | sed 's/^_//' | sort -u \
        >"$TMP/exported.txt"
    diff "$TMP/declared.txt" "$TMP/exported.txt" >&2 ||
        fail "$1: exported names (>) differ from cccc.h (<)"

    bin=$(find "$OUT" -name core_shared_check -type f | head -1)
    [ -n "$bin" ] || fail "no core_shared_check binary"
    "$bin" "$lib" $2 >"$TMP/run.txt" 2>&1 ||
        { cat "$TMP/run.txt" >&2; fail "core_shared_check failed with $1"; }
}

sed -nE 's/^[A-Za-z].*[ *](cc_[a-z0-9_]+)\(.*/\1/p' src/core/cccc.h | sort -u \
    >"$TMP/declared.txt"
check core_lib_shared
check core_lib_shared_comptime comptime
exit 0
