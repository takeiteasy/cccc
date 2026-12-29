# Overflow builtins refuse a _BitInt over 128 bits, which no host builtin takes.
. "$(dirname "$0")/lib.sh"

printf 'int main(void) { _BitInt(200) x = 1; int r; return __builtin_add_overflow(x, 1, &r); }\n' >a.c
printf 'int main(void) { _BitInt(200) r; return __builtin_add_overflow(1, 1, &r); }\n' >b.c
for f in a b; do
    "$CCCC" $f.c -o $f >out.txt 2>&1 && fail "$f.c compiled"
    grep -q "a _BitInt over 128 bits is not supported" out.txt || fail "$f: $(cat out.txt)"
done
exit 0
