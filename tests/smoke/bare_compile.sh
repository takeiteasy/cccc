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
