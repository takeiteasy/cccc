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

# A directory with a bundled plugin's name does not shadow it.
mkdir checked
printf 'int f(int *p [[cccc::array, cccc::count(1)]]) { return p[1]; }\nint main(void) { int v[2] = {0}; return f(v); }\n' >plain.c
expect_exit 255 "$CCCC" run --plugin=checked plain.c
expect_fail "$CCCC" run --plugin=checked -fno-preprocess plain.c
printf '#include <cccc/building.h>\n' >build.c
expect_fail "$CCCC" build --plugin=checked build.c
