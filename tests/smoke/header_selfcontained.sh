# Every header under src/ compiles on its own, and nothing in src/core or
# src/stdlib includes a header that lives in src/cccc.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

if cc -std=c23 -x c -E /dev/null >/dev/null 2>&1; then STD=c23; else STD=c2x; fi
[ "$(uname -s)" = Darwin ] || FEATURE="-D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L"
case $(uname -m) in x86_64) FFI_ARCH=x86 ;; *) FFI_ARCH=aarch64 ;; esac
CFLAGS="-std=$STD $FEATURE -w -fsyntax-only -I$ROOT/src -I$ROOT/src/core -I$ROOT/src/cccc -I$ROOT/vendor -I$ROOT/src/ffi -I$ROOT/vendor/libffi/include -I$ROOT/vendor/libffi/src/$FFI_ARCH $(pkg-config --cflags libffi 2>/dev/null)"
cd "$ROOT" || exit 2

for h in src/cccc.h src/core/*.h src/cccc/*.h; do
    printf '#include "%s"\n' "$(basename "$h")" >"$TMP/tu.c"
    cc $CFLAGS "$TMP/tu.c" 2>"$TMP/err.txt" || {
        head -5 "$TMP/err.txt" >&2
        fail "$h is not self-contained"
    }
done

for h in src/cccc/*.h; do
    name=$(basename "$h")
    grep -nE "#include \"(\./|\.\./)*(cccc/)?$name\"" src/core/*.c src/core/*.h src/stdlib/*.c src/stdlib/*.h 2>/dev/null >>"$TMP/leak.txt"
done
[ -s "$TMP/leak.txt" ] && fail "core includes a src/cccc header: $(tr '\n' ' ' <"$TMP/leak.txt")"
exit 0
