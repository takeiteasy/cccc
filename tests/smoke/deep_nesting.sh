# Deeply nested input compiles, and nesting past the stack's limit is a
# diagnostic rather than a crash.
. "$(dirname "$0")/lib.sh"

# rep N TEXT: TEXT written N times.
rep() { awk -v n="$1" -v s="$2" 'BEGIN { for (i = 0; i < n; i++) printf "%s", s }' || fail "awk"; }

N=5000

{ printf 'int main(void) { return '; rep $N '('; printf '42'; rep $N ')'; echo '; }'; } >parens.c
expect_exit 42 "$CCCC" run parens.c

{
    printf 'int main(void) { int x = %d; ' $((N - 1))
    awk -v n=$N 'BEGIN { for (i = 0; i < n; i++) printf "%sif (x == %d) return 42;\n", (i ? "else " : ""), i }' || fail "awk"
    echo 'return 1; }'
} >elseif.c
expect_exit 42 "$CCCC" run elseif.c

{ printf 'int main(void) {\n'; rep $N '{\n'; rep $N '}\n'; echo 'return 42; }'; } >blocks.c
expect_exit 42 "$CCCC" run blocks.c

{ printf '#if '; rep $N '('; printf '1'; rep $N ')'; printf '\nint main(void) { return 42; }\n#endif\n'; } >pp.c
expect_exit 42 "$CCCC" run pp.c

# One level per line, so the diagnostic is not lost to a long source line.
{ printf 'int main(void) { return\n'; rep 400000 '(\n'; printf '42'; rep 400000 ')'; echo '; }'; } >too_deep.c
expect_exit 1 "$CCCC" run too_deep.c
grep -q 'nesting too deep' err.txt out.txt || fail "no 'nesting too deep' diagnostic"
