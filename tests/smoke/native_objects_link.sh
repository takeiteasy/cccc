# Separately compiled objects (cccc -c) link together: the native shims for
# <threads.h>, <uchar.h> and wide _BitInt have internal linkage.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >shared.h <<'EOF'
#include <stdckdint.h>
#include <threads.h>
#include <uchar.h>

static int worker(void *arg) {
    (void)arg;
    return 0;
}

static inline int exercise(void) {
    thrd_t t;
    thrd_create(&t, worker, 0);
    thrd_join(t, 0);
    mtx_t m;
    mtx_init(&m, mtx_plain);
    mtx_lock(&m);
    mtx_unlock(&m);
    mtx_destroy(&m);
    char32_t c32;
    mbstate_t st = {0};
    mbrtoc32(&c32, "a", 1, &st);
    unsigned _BitInt(200) w = 5;
    w *= 3;
    w /= 3;
    return (int)(w - 5) + (c32 == U'a' ? 0 : 1);
}
EOF
printf '#include "shared.h"\nint helper(void);\nint main(void) { return exercise() + helper() + 42; }\n' >main.c
printf '#include "shared.h"\nint helper(void) { return exercise(); }\n' >helper.c

expect_exit 0 "$CCCC" -c main.c
expect_exit 0 "$CCCC" -c helper.c
expect_exit 0 "$CC" main.o helper.o -o app -lm -pthread
expect_exit 42 ./app

# Only the program's own functions are visible across the objects.
for o in main helper; do
    nm -g "$o.o" | awk '$2 ~ /^[TDBS]$/ { print $3 }' | sed 's/^_//' | sort >"$o.syms"
done
extra=$(comm -12 main.syms helper.syms)
[ -z "$extra" ] || fail "both objects define: $extra"
