# __attribute__((malloc(fn, pos))) in lowered C: gcc warns about a pointer
# released with the wrong function, and clang never sees the attribute.
. "$(dirname "$0")/lib.sh"

cat >handle.c <<'EOF2'
#include <stdlib.h>
typedef struct { int x; } Handle;
static void handle_close(int why, Handle *h) { (void)why; free(h); }
__attribute__((malloc(handle_close, 2)))
static Handle *handle_open(void) { return calloc(1, sizeof(Handle)); }
int main(int argc, char **argv) {
    (void)argv;
    Handle *h = handle_open();
    if (argc > 1) free(h);
    else handle_close(0, h);
    return 42;
}
EOF2

# A host compiler that keeps the C it is given.
cat >keep-cc <<'EOF2'
#!/bin/sh
for a in "$@"; do case $a in *.c) cp "$a" "$KEEP/lowered.c" ;; esac; done
exec "$REAL_CC" "$@"
EOF2
chmod +x keep-cc

check() {
    expect_exit 0 env KEEP="$TMP" REAL_CC="$1" CCCC_NATIVE_CC="$TMP/keep-cc" \
        "$CCCC" handle.c -o app
    expect_exit 42 ./app
    "$1" -Wall -Wextra -c lowered.c -o lowered.o 2>warnings.txt ||
        fail "$1 rejects the lowered C"
}

if gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16); then
    check "$gcc"
    grep -q 'Wmismatched-dealloc' warnings.txt || fail "gcc gives no warning"
fi
if clang=$(find_family clang clang cc); then
    check "$clang"
    ! grep -q 'malloc' warnings.txt || fail "clang sees the attribute"
fi

# A static of the same name in two files is renamed in both places, and two
# builtins stay apart.
for i in 1 2; do
    cat >part$i.c <<EOF2
#include <stdlib.h>
static void release(void *p) { free(p); }
__attribute__((malloc(release), malloc(__builtin_free), malloc(__builtin_malloc)))
static void *get(void) { return malloc(4); }
int use$i(void) { release(get()); return 21; }
EOF2
done
echo 'int use2(void); int main(void) { return use1() + use2(); }' >>part1.c
expect_exit 0 env KEEP="$TMP" REAL_CC="$(real_cc)" \
    CCCC_NATIVE_CC="$TMP/keep-cc" "$CCCC" part1.c part2.c -o app
expect_exit 42 ./app
[ "$(grep -c '__malloc__(release[a-z0-9_]*, 1)' lowered.c)" = 2 ] ||
    fail "the attribute is not on both functions"
grep -q '__malloc__(release__cccc' lowered.c || fail "no renamed function"
grep -q '__malloc__(__builtin_free, 1).*__malloc__(__builtin_malloc, 1)' \
    lowered.c || fail "a builtin is missing"
