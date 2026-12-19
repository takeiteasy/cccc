# The minimal core library (`make lib MINIMAL=1`, `core_lib_minimal`) leaves out
# the serializer, safety detectors and debugger engine, keeps what an embedder
# calls, and refuses the dropped features with a message.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

cd "$ROOT" || exit 2
"$CCCC" build build.c core_lib_minimal core_minimal_check --out-dir="$TMP/out" \
    >"$TMP/build.txt" 2>&1 ||
    { cat "$TMP/build.txt" >&2; fail "minimal library did not build"; }
lib=$(find "$TMP/out" -name 'libcccc_core_min.a' | head -1)
[ -n "$lib" ] || fail "no libcccc_core_min.a"

nm -g "$lib" >"$TMP/syms.txt" 2>/dev/null
for sym in cc_call cc_find_function_entry cc_new; do
    grep -Eq " T _?$sym\$" "$TMP/syms.txt" || fail "minimal library lacks $sym"
done
for sym in cc_serialize_program cc_add_breakpoint cc_debug_frames; do
    ! grep -Eq " T _?$sym\$" "$TMP/syms.txt" || fail "minimal library has $sym"
done

ar t "$lib" >"$TMP/members.txt"
for member in safety_heap safety_stack serialize_program shim_table debug; do
    ! grep -q "^$member\.[co]*\$\|^$member\.c\.o\$" "$TMP/members.txt" ||
        fail "minimal library contains $member"
done

bin=$(find "$TMP/out" -name core_minimal_check -type f | head -1)
[ -n "$bin" ] || fail "no core_minimal_check binary"
"$bin" >"$TMP/run.txt" 2>&1 || { cat "$TMP/run.txt" >&2; fail "core_minimal_check failed"; }
grep -q "is not built into this library" "$TMP/run.txt" || fail "no refusal message"
exit 0
