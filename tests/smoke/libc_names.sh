# Functions named like library ones, in a program of several files: a static
# belongs to its file, a global one to the whole program.
. "$(dirname "$0")/lib.sh"

cat >lib.c <<'C'
int lib_value(void) { return 5; }
int lib_other(void) { return 6; }
C
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac
"$(real_cc)" -shared -fPIC -o "libnames.$ext" lib.c || fail "library build"

cat >static_main.c <<'C'
#include <stdlib.h>
#include <unistd.h>
int other(void);
int main(void) {
    char c;
    int (*at)(int) = abs;
    return read(-1, &c, 1) == -1 && getpid() > 1 && abs(-3) == 3 &&
                   at(-3) == 3 ? other() : 1;
}
C
cat >static_other.c <<'C'
static long read(int f) { return f; }
static inline int getpid(void) { return 1; }
static int abs(int n) { return n - 1; }
int other(void) { return read(42) + getpid() + abs(0); }
C
cat >global_main.c <<'C'
#include <stdlib.h>
#include <unistd.h>
static int (*const abs_at)(int) = abs;
int main(void) {
    int (*at)(int) = abs;
    void *p = malloc(1);
    int ok = abs(-3) == 42 && at(-3) == 42 && abs_at(-3) == 42 && getpid() == 43 && labs(-3) == 44 &&
             p == (void *)8;
    free(p);
    return ok ? 42 : 1;
}
C
cat >global_other.c <<'C'
#include <stddef.h>
int abs(int n) { return 42; }
int getpid(void) { return 43; }
[[gnu::weak]] long labs(long n) { return 44; }
void *malloc(size_t n) { return (void *)8; }
void free(void *p) {}
C
# A GNU inline-only body serves its own file; the others call the library's.
cat >inline_main.c <<'C'
#include <stdlib.h>
#include <unistd.h>
int other(void);
static int (*const abs_at)(int) = abs;
int main(void) {
    char c;
    return abs(-3) == 3 && abs_at(-3) == 3 && read(-1, &c, 1) == -1 ? other() : 1;
}
C
cat >inline_other.c <<'C'
extern inline __attribute__((gnu_inline, always_inline)) int abs(int n) { return 42; }
extern inline __attribute__((gnu_inline, always_inline)) long read(int f, void *p, unsigned long n) { return 0; }
int other(void) { return abs(1) + read(0, 0, 0); }
C
cat >weak_main.c <<'C'
[[gnu::weak]] int pick(void) { return 1; }
static int (*const pick_at)(void) = pick;
int main(void) { return pick_at(); }
C
printf 'int pick(void) { return 42; }\n' >weak_other.c
cat >lib_main.c <<'C'
int lib_value(void);
int lib_other(void);
int other(void);
int main(void) { return lib_value() == 5 && lib_other() == 60 ? other() : 1; }
C
cat >lib_user.c <<'C'
static int lib_value(void) { return 42; }
int lib_other(void) { return 60; }
int other(void) { return lib_value(); }
C

cat >proto_main.c <<'C'
int abs(int);
int other(void);
int main(void) { return abs(-3) == 3 ? other() : 1; }
C
cat >proto_other.c <<'C'
#include <stdlib.h>
extern inline __attribute__((gnu_inline)) int abs(int n) { return 42; }
int other(void) { return abs(1); }
C

for pair in static inline proto; do
    expect_exit 42 "$CCCC" run ${pair}_main.c ${pair}_other.c
    expect_exit 42 "$CCCC" run ${pair}_other.c ${pair}_main.c
    expect_exit 0 "$CCCC" ${pair}_main.c ${pair}_other.c -o program
    expect_exit 42 ./program
    expect_exit 0 "$CCCC" ${pair}_other.c ${pair}_main.c -o program
    expect_exit 42 ./program
done
expect_exit 42 "$CCCC" run global_main.c global_other.c
expect_exit 42 "$CCCC" run global_other.c global_main.c
expect_exit 42 "$CCCC" run weak_main.c weak_other.c
expect_exit 42 "$CCCC" run weak_other.c weak_main.c
expect_exit 42 "$CCCC" run -L . -l names lib_main.c lib_user.c
expect_exit 42 "$CCCC" run -L . -l names lib_user.c lib_main.c
exit 0
