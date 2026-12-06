# src/core reaches the comptime engine only through src/core/parse_site.c and
# the ComptimeVmHooks table: no core object leaves a symbol undefined that the
# engine's files define (bar the seam named below).
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

if cc -std=c23 -x c -E /dev/null >/dev/null 2>&1; then STD=c23; else STD=c2x; fi
[ "$(uname -s)" = Darwin ] || FEATURE="-D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L"
CFLAGS="-std=$STD $FEATURE -w -O0 -I$ROOT/src -I$ROOT/src/core -I$ROOT/src/cccc $(pkg-config --cflags libffi 2>/dev/null)"
cd "$ROOT" || exit 2
mkdir "$TMP/core" "$TMP/cccc"
for f in src/core/*.c; do
    cc $CFLAGS -c "$f" -o "$TMP/core/$(basename "$f" .c).o" || fail "compile $f"
done
ENGINE="macros comptime_args comptime_policy reflection"
for f in $ENGINE; do
    cc $CFLAGS -c "src/cccc/$f.c" -o "$TMP/cccc/$f.o" || fail "compile $f.c"
done

nm -u "$TMP"/core/*.o | awk 'NF>0 {print $NF}' | sort -u >"$TMP/undef.txt"
nm -g --defined-only "$TMP"/core/*.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/core_def.txt"
nm -g --defined-only "$TMP"/cccc/*.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/engine_def.txt"
# cc_record_emit_source (preprocess.c) is the seam the pragma definitions
# remove (docs/PLAN-m1.md).
comm -23 "$TMP/undef.txt" "$TMP/core_def.txt" | comm -12 - "$TMP/engine_def.txt" |
    grep -Ev '^_?cc_record_emit_source$' >"$TMP/leak.txt"
[ -s "$TMP/leak.txt" ] && fail "core calls into the engine: $(tr '\n' ' ' <"$TMP/leak.txt")"
exit 0
