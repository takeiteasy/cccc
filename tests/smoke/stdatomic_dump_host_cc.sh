# --emit=preprocessed output of <stdatomic.h> compiles and runs under each real
# host compiler, in a strict and in the newest standard.
. "$(dirname "$0")/lib.sh"

cat >at.c <<'EOS'
#include <stdatomic.h>
atomic_int x = 1;
atomic_char ch = 2;
_Atomic(int *) p;
_Atomic(long long *) q;
int arr[8];
long long larr[8];
atomic_flag fl = ATOMIC_FLAG_INIT;
int main(void) {
    int e = 1;
    p = arr;
    q = larr;
    atomic_store(&x, 5);
    if (atomic_load(&x) != 5) return 1;
    if (atomic_exchange(&x, 7) != 5) return 2;
    e = 7;
    if (!atomic_compare_exchange_strong(&x, &e, 9) || x != 9) return 3;
    e = 9;
    while (!atomic_compare_exchange_weak(&x, &e, 10)) {}
    if (atomic_fetch_add(&x, 2) != 10 || atomic_fetch_sub(&x, 1) != 12) return 4;
    if (atomic_fetch_or(&x, 4) != 11 || atomic_fetch_and(&x, 7) != 15 ||
        atomic_fetch_xor(&x, 1) != 7)
        return 5;
    atomic_fetch_add(&p, 3);
    atomic_fetch_sub(&p, 1);
    atomic_fetch_add(&q, 2);
    if (p - arr != 2 || q - larr != 2) return 6;
    atomic_store(&ch, 3);
    if (atomic_load(&ch) != 3 || atomic_fetch_add(&ch, 1) != 3 || ch != 4) return 7;
    if (atomic_flag_test_and_set(&fl) || !atomic_flag_test_and_set(&fl)) return 8;
    atomic_flag_clear(&fl);
    if (atomic_flag_test_and_set(&fl)) return 9;
    return x == 6 ? 42 : 10;
}
EOS

# check_host LABEL CC
check_host() {
    for std in c11 c23; do
        expect_exit 0 "$CCCC" --std=$std --emit=preprocessed at.c
        cp out.txt at_$std.i
        ! grep -Eq '(^|[^_])typeof\(' at_$std.i || fail "$std dump has a bare typeof"
        expect_exit 0 "$2" -std=$std -x c -w -o at_out at_$std.i
        expect_exit 42 ./at_out
        echo "ok: $1 -std=$std runs the dump"
    done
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
