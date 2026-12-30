# The width-0 unnamed bit-field struct's layout guard against a real clang and
# a real gcc host: succeeds when the host lays the struct out as
# cccc folded it, and otherwise fails naming the type. The same for an _Atomic
# object of an odd size, which only clang pads. A member with a type from
# <stdint.h> keeps the guard.
. "$(dirname "$0")/lib.sh"

cat >probe.c <<'EOS'
#include <stdio.h>
struct probe_zero_width_bitfield { char c; int : 0; char d; };
int main(void) {
    printf("%zu/%zu\n", sizeof(struct probe_zero_width_bitfield),
           _Alignof(struct probe_zero_width_bitfield));
    return 0;
}
EOS
cat >stdint_zw.c <<'EOS'
#include <stdint.h>
struct stdint_zero_width_bitfield { uint8_t c; int : 0; uint8_t d; } g_stdint;
int main(void) { return 42; }
EOS
cat >zw.c <<'EOS'
struct lg1172_zero_width_bitfield {
    char c;
    int : 0;
    char d;
};
struct lg1172_zero_width_bitfield g_zw;

// Its own alignment is more than its members give it on macOS and x86_64.
struct __attribute__((aligned(2))) aligned_zero_width_bitfield {
    char c;
    int : 0;
    char d;
} g_aligned;

int main(void) { return 42; }
EOS

expect_exit 0 "$CCCC" --emit=expanded zw.c
size=$(sed -n 's/.*sizeof(struct lg1172_zero_width_bitfield) == \([0-9]*\).*/\1/p' out.txt | head -1)
align=$(sed -n 's/.*_Alignof(struct lg1172_zero_width_bitfield) == \([0-9]*\).*/\1/p' out.txt | head -1)
[ -n "$size" ] && [ -n "$align" ] || fail "cannot read the folded layout from -m output"
folded=$size/$align

cat >atomic_probe.c <<'EOS'
typedef struct { char c[3]; } S3;
int main(void) { return sizeof(_Atomic S3); }
EOS
cat >atomic.c <<'EOS'
#include <stdlib.h>
typedef struct { char c[3]; } S3;
struct { S3 s; char next; } plain = {{{1, 2, 3}}, 9};
_Atomic S3 g = {{1, 2, 3}};

int main(void) {
    _Atomic S3 *p = malloc(4 * sizeof *p);
    S3 v = {{4, 5, 6}};
    p[3] = v;
    v = p[3];
    // An object not declared _Atomic has no padding to write.
    __atomic_store_n(&plain.s, v, __ATOMIC_SEQ_CST);
    S3 w = __atomic_load_n(&plain.s, __ATOMIC_SEQ_CST), x = g;
    return w.c[2] == 6 && x.c[2] == 3 && plain.next == 9 ? 42 : 1;
}
EOS
expect_exit 42 "$CCCC" run atomic.c
"$CCCC" run atomic_probe.c >/dev/null 2>&1
atomic_folded=$?

# check_atomic LABEL CC
check_atomic() {
    expect_exit 0 "$2" -w -o atomic_probe atomic_probe.c
    ./atomic_probe
    if [ $? -eq "$atomic_folded" ]; then
        CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -o atomic_out atomic.c
        expect_exit 42 ./atomic_out
        echo "ok: $1 agrees on a 3-byte _Atomic object"
    else
        CCCC_NATIVE_CC=$2 expect_fail "$CCCC" -o atomic_out atomic.c
        grep -q 'layout disagreement: _Atomic' err.txt || {
            cat err.txt >&2
            fail "$1 lays a 3-byte _Atomic object out differently; the guard should say so"
        }
        echo "ok: $1 lays a 3-byte _Atomic object out differently: the guard failed"
    fi
}

# check_host LABEL CC
check_host() {
    expect_exit 0 "$2" -w -o probe_out probe.c
    expect_exit 0 ./probe_out
    actual=$(cat out.txt)
    if [ "$actual" = "$folded" ]; then
        CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -o zw_out zw.c
        expect_exit 42 ./zw_out
        CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -o zw_out stdint_zw.c
        expect_exit 42 ./zw_out
        echo "ok: $1 agrees with cccc's $folded"
    else
        CCCC_NATIVE_CC=$2 expect_fail "$CCCC" -o zw_out zw.c
        grep -q lg1172_zero_width_bitfield err.txt || {
            cat err.txt >&2
            fail "$1 lays the struct out as $actual (cccc folded $folded); the guard should name the type"
        }
        CCCC_NATIVE_CC=$2 expect_fail "$CCCC" -o zw_out stdint_zw.c
        grep -q stdint_zero_width_bitfield err.txt || {
            cat err.txt >&2
            fail "$1: a uint8_t member turned the guard off"
        }
        echo "ok: $1 lays it out as $actual (cccc folded $folded): the guard failed naming the type"
    fi
}

checked=0
if clang=$(find_family clang clang cc); then
    check_host clang "$clang"
    check_atomic clang "$clang"
    checked=1
fi
if gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16); then
    check_host gcc "$gcc"
    check_atomic gcc "$gcc"
    checked=1
fi
[ "$checked" -eq 1 ] || echo "skip: no real clang or gcc on PATH"
