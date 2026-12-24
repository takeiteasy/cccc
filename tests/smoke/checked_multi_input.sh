# Checked pointers in more than one translation unit: one run, one native
# build, and objects compiled apart.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >helper.c <<'EOF2'
#include <cccc/checked.h>
int at(int *p @array @count(n), int n, int i) { return p[i]; }
EOF2
cat >main.c <<'EOF2'
#include <cccc/checked.h>
int at(int *p, int n, int i);
int last(int *p @array @count(2)) { return p[1]; }
int main(int argc, char **argv) {
    int v[2] = {20, 22};
    return at(v, 2, argc - 1) + last(v);
}
EOF2

expect_exit 42 "$CCCC" run main.c helper.c
expect_exit 255 "$CCCC" run main.c helper.c -- past the end

expect_exit 0 "$CCCC" main.c helper.c -o app
expect_exit 42 ./app
expect_exit 255 ./app past the end

expect_exit 0 "$CCCC" -c main.c
expect_exit 0 "$CCCC" -c helper.c
expect_exit 0 "$CC" main.o helper.o -o linked
expect_exit 42 ./linked
expect_exit 255 ./linked past the end

# A libc name is the program's own where another input defines it differently.
cat >own.c <<'EOF2'
#include <cccc/checked.h>
struct q {
    int value;
};
int write(struct q *q, int value) { return q->value = value; }
EOF2
cat >user.c <<'EOF2'
#include <cccc/checked.h>
struct q {
    int value;
};
int write(struct q *q, int value);
int main(void) {
    struct q q;
    return write(&q, 42);
}
EOF2
expect_exit 42 "$CCCC" run user.c own.c

# The libc bounds come with the plugin too.
printf '#include <string.h>\nint main(void) { char a[2], b[4] = "abc"; strcpy(a, b); return 0; }\n' >libc.c
expect_exit 255 "$CCCC" run --plugin=checked libc.c

# A directory with a bundled plugin's name does not shadow it.
mkdir checked
printf 'int f(int *p [[cccc::array, cccc::count(1)]]) { return p[1]; }\nint main(void) { int v[2] = {0}; return f(v); }\n' >plain.c
expect_exit 255 "$CCCC" run --plugin=checked plain.c
expect_fail "$CCCC" run --plugin=checked -fno-preprocess plain.c
printf '#include <cccc/building.h>\n' >build.c
expect_fail "$CCCC" build --plugin=checked build.c

# A file that includes the header checks the others too, in either order.
cat >plain.c <<'EOF2'
#include <cccc/checked.h>
int main(void) {
    int a[2] = {20, 22};
    int *p @array @count(2) = a;
    return p[0] + p[1];
}
EOF2
echo 'int empty;' >empty.c
printf '#include <string.h>\nvoid fill(void) { char a[2]; memcpy(a, "abcdef", 6); }\n' >over.c
printf '#include <cccc/checked.h>\nvoid fill(void);\nint main(void) { fill(); return 0; }\n' >calls.c
for order in "plain.c empty.c" "empty.c plain.c"; do
    expect_exit 42 "$CCCC" run $order
done
for order in "calls.c over.c" "over.c calls.c"; do
    expect_exit 255 "$CCCC" run $order
    expect_exit 0 "$CCCC" $order -o over
    expect_exit 255 ./over
done

# With the checks off, a string passed where it does not fit is not compared.
cat >strings.c <<'EOF2'
#include <cccc/checked.h>
void sink(char *p @array @count(n), int n) {}
void f(char *s @ntarray) {
    sink(s, 50);
    char *t = dynamic_count(s, 50);
    (void)t;
}
int main(void) {
    char b[60] = "hello";
    f(b);
    return 42;
}
EOF2
expect_exit 255 "$CCCC" run strings.c
expect_exit 42 "$CCCC" run --plugin-opt=checked=off strings.c

# A libc function the program defines itself has no built-in bounds, called
# through a pointer or not; and without checks, a pointer call compares nothing.
cat >own.c <<'EOF2'
#include <cccc/checked.h>
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n) { return d; }
int main(void) {
    char a[4], b[8] = {0};
    void *(*copy)(void *, const void *, size_t) = memcpy;
    return copy(a, b, 8) == a ? 42 : 1;
}
EOF2
expect_exit 42 "$CCCC" run own.c
cat >pointer.c <<'EOF2'
#include <cccc/checked.h>
#include <string.h>
int main(void) {
    struct { char a[4], rest[4]; } s;
    char b[8] = {0};
    char *(*copy)(char *, const char *, size_t) = strncpy;
    return copy(s.a, b, 8) == s.a ? 42 : 1;
}
EOF2
expect_exit 255 "$CCCC" run pointer.c
expect_exit 42 "$CCCC" run --plugin-opt=checked=off pointer.c

# Comparing a pointer with functions the program only declares needs nothing
# the host's libc may lack, such as memset_explicit.
cat >declared.c <<'EOF2'
#include <cccc/checked.h>
#include <string.h>
int main(void) {
    char a[8];
    void *(*set)(void *, int, size_t) = memset;
    return set(a, 0, 8) == a ? 42 : 1;
}
EOF2
expect_exit 0 "$CCCC" declared.c -o declared
expect_exit 42 ./declared
expect_exit 0 "$CCCC" -c declared.c
expect_exit 0 "$CC" declared.o -o declared_linked
expect_exit 42 ./declared_linked
