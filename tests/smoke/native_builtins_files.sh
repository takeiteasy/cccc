# The __builtin_ string functions need no header in any file of a native build.
. "$(dirname "$0")/lib.sh"

for f in one two; do
    cat >$f.c <<EOF2
int $f(int n) {
    int a = n, b, c, d;
    __builtin_memset(&b, 0, sizeof b);
    __builtin_memcpy(&c, &a, sizeof a);
    __builtin_memmove(&d, &c, sizeof c);
    if (__builtin_memcmp(&d, &a, sizeof a) || __builtin_strcmp("a", "a"))
        return 0;
    return b + d + (int)__builtin_strlen("$f");
}
EOF2
done
printf 'int one(int n), two(int n);\nint main(void) { return one(16) + two(20); }\n' >main.c
expect_exit 42 "$CCCC" run main.c one.c two.c
expect_exit 0 "$CCCC" main.c one.c two.c -o out
expect_exit 42 ./out
