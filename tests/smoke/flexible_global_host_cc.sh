# An initialised flexible-struct global passed by value stays sizeof-bounded
# under each real host compiler (gcc copies the whole object otherwise).
. "$(dirname "$0")/lib.sh"

cat >fg.c <<'EOS'
#include <stdarg.h>
struct G {
    long long a, b, c;
    int       tail[];
};
struct G gg = {1, 2, 3, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}};

[[gnu::noinline]] static long long sum_g(struct G s) { return s.a + s.b + s.c; }
[[gnu::noinline]] static long long va_g(int n, ...) {
    va_list ap;
    va_start(ap, n);
    struct G s = va_arg(ap, struct G);
    va_end(ap);
    return s.a + s.b + s.c;
}

int main(void) {
    volatile long long guard[8];
    for (int i = 0; i < 8; i++)
        guard[i] = -1;
    long long r = sum_g(gg) + va_g(1, gg);
    for (int i = 0; i < 8; i++)
        if (guard[i] != -1)
            return 1;
    return r == 12 ? 42 : 2;
}
EOS

# check_host LABEL CC
check_host() {
    CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -o fg_out fg.c
    expect_exit 42 ./fg_out
    echo "ok: $1 keeps the by-value copy bounded"
}

checked=0
if clang=$(find_family clang clang cc); then
    check_host clang "$clang"
    checked=1
fi
if gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16); then
    check_host gcc "$gcc"
    checked=1
fi
[ "$checked" -eq 1 ] || echo "skip: no real clang or gcc on PATH"
