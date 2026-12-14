# A bare compile builds ./a.out; -c writes an object; `cccc -` reads stdin.
. "$(dirname "$0")/lib.sh"

echo 'int main(void) { return 42; }' >prog.c
rm -f a.out
expect_exit 0 "$CCCC" prog.c
[ -f a.out ] || fail "./a.out was not written"
expect_exit 42 ./a.out

rm -f prog.o a.out
expect_exit 0 "$CCCC" -c prog.c
[ -f prog.o ] || fail "./prog.o was not written"
[ ! -f a.out ] || fail "-c linked an executable"

rm -f a.out
expect_exit 0 sh -c "\"$CCCC\" - <prog.c"
expect_exit 42 ./a.out

# The cc letters: -S assembly, -g debug info, -s strip, -w, -std=.
rm -f prog.s
expect_exit 0 "$CCCC" -S prog.c
[ -s prog.s ] || fail "-S wrote no prog.s"
expect_exit 0 "$CCCC" -g -s -w -std=c11 prog.c -o letters
expect_exit 42 ./letters
expect_fail "$CCCC" -C -E prog.c
expect_fail "$CCCC" run -g prog.c
