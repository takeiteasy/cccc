# src/core reaches the comptime engine in src/cccc/macros.c only through
# src/core/parse_site.c: no core object leaves a symbol undefined that macros.c
# defines (bar the two seams named below).
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

CFLAGS="-std=c23 -w -O0 -I$ROOT/src -I$ROOT/src/core -I$ROOT/src/cccc $(pkg-config --cflags libffi 2>/dev/null)"
cd "$ROOT" || exit 2
mkdir "$TMP/core" "$TMP/cccc"
for f in src/core/*.c; do
    cc $CFLAGS -c "$f" -o "$TMP/core/$(basename "$f" .c).o" || fail "compile $f"
done
cc $CFLAGS -c src/cccc/macros.c -o "$TMP/cccc/macros.o" || fail "compile macros.c"

nm -u "$TMP"/core/*.o | awk 'NF>0 {print $NF}' | sort -u >"$TMP/undef.txt"
nm -g --defined-only "$TMP"/core/*.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/core_def.txt"
nm -g --defined-only "$TMP"/cccc/macros.o | awk 'NF==3 {print $3}' | sort -u >"$TMP/macros_def.txt"
# cc_builtins (vm.c) and cc_record_emit_source (preprocess.c) are the seams the
# comptime API redesign and the pragma definitions remove (docs/PLAN-m1.md).
comm -23 "$TMP/undef.txt" "$TMP/core_def.txt" | comm -12 - "$TMP/macros_def.txt" |
    grep -Ev '^_?(cc_builtins|cc_record_emit_source)$' >"$TMP/leak.txt"
[ -s "$TMP/leak.txt" ] && fail "core calls into macros.c: $(tr '\n' ' ' <"$TMP/leak.txt")"
exit 0
