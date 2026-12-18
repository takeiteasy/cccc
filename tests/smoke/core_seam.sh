# The core (src/core, src/stdlib) depends on nothing in src/cccc: no core
# object leaves a symbol undefined that a src/cccc file defines, bar the seams
# docs/PLAN-m1.md still lists.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

if cc -std=c23 -x c -E /dev/null >/dev/null 2>&1; then STD=c23; else STD=c2x; fi
[ "$(uname -s)" = Darwin ] || FEATURE="-D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L"
case $(uname -m) in x86_64) FFI_ARCH=x86 ;; *) FFI_ARCH=aarch64 ;; esac
CFLAGS="-std=$STD $FEATURE -w -O0 -I$ROOT/src -I$ROOT/src/core -I$ROOT/src/cccc -I$ROOT/vendor -I$ROOT/src/ffi -I$ROOT/vendor/libffi/include -I$ROOT/vendor/libffi/src/$FFI_ARCH $(pkg-config --cflags libffi 2>/dev/null)"
cd "$ROOT" || exit 2
mkdir "$TMP/core" "$TMP/cccc"
for f in src/core/*.c src/stdlib/*.c; do
    cc $CFLAGS -c "$f" -o "$TMP/core/$(basename "$f" .c).o" || fail "compile $f"
done
for f in src/cccc/*.c; do
    cc $CFLAGS -c "$f" -o "$TMP/cccc/$(basename "$f" .c).o" || fail "compile $f"
done

nm -u "$TMP"/core/*.o | awk 'NF>0 {print $NF}' | sort -u >"$TMP/undef.txt"
nm -g --defined-only "$TMP"/core/*.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/core_def.txt"
nm -g --defined-only "$TMP"/cccc/*.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/cccc_def.txt"
comm -23 "$TMP/undef.txt" "$TMP/core_def.txt" | comm -12 - "$TMP/cccc_def.txt" >"$TMP/leak.txt"
[ -s "$TMP/leak.txt" ] && fail "core calls into src/cccc: $(tr '\n' ' ' <"$TMP/leak.txt")"
exit 0
