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

# The cc letters: -S assembly, -w, -std=; words after -- go to the host cc.
rm -f prog.s
expect_exit 0 "$CCCC" -S prog.c
[ -s prog.s ] || fail "-S wrote no prog.s"
expect_exit 0 "$CCCC" -w -std=c11 prog.c -o letters -- -g -s
expect_exit 42 ./letters
expect_exit 0 "$CCCC" -c prog.c -o prog.o -- -O2
expect_fail "$CCCC" -g prog.c
expect_fail "$CCCC" -C --emit=preprocessed prog.c
expect_fail "$CCCC" --emit=ast prog.c -- -O2
expect_fail "$CCCC" --testing prog.c -- -O2
