# An aligned element of up to 8 bytes is accessed inline in a native build: no
# host compiler falls back to a libatomic call. A volatile store is kept.
. "$(dirname "$0")/lib.sh"

cat >el.c <<'EOS'
#include <stdatomic.h>
typedef struct { int a, b; } Pair;
struct Holder { char pad; int plain; _Atomic int ints[2]; };
_Atomic int ints[4];
_Atomic Pair pairs[4];
_Atomic(int *) ptrs[4];
int plain[4];
struct Holder holders[2];
void set(int i, Pair p, int *q) { ints[i] = 3; pairs[i] = p; ptrs[i] = q; }
int get(int i) { Pair p = pairs[i]; return ints[i] + p.b + *ptrs[i]; }
int update(int i) {
    ints[i] += 2;
    atomic_fetch_add(&ints[i], 1);
    holders[i].ints[i]++;
    return __atomic_fetch_add(&plain[i], 1, __ATOMIC_SEQ_CST) +
           __atomic_fetch_add(&holders[i].plain, 1, __ATOMIC_SEQ_CST);
}
EOS
cat >vol.c <<'EOS'
volatile int v[4];
void twice(int i) { v[i] = 1234; v[i] = 4321; }
EOS

check_host() {
    CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -c el.c -o el.o -- -O2
    ! nm -u el.o | grep -q '__atomic_' || fail "$1 calls libatomic"
    CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -S vol.c -o vol.s -- -O2
    { grep -q 1234 vol.s && grep -q 4321 vol.s; } ||
        fail "$1 drops a volatile store"
    echo "ok: $1"
}

if clang=$(find_family clang clang cc); then
    check_host clang "$clang"
fi
if gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16); then
    check_host gcc "$gcc"
fi

# The step that tells clang an element is aligned is left out for a packed one.
cat >packed.c <<'EOS'
struct [[gnu::packed]] Packed { char pad; _Atomic int ints[2]; int plain[2]; } p;
void set(int i) { p.ints[i] = 3; }
int add(int i) { return __atomic_fetch_add(&p.plain[i], 1, __ATOMIC_SEQ_CST); }
EOS
cat >keep.sh <<EOS
#!/bin/sh
for a; do case \$a in *.c) cp "\$a" "$TMP/lowered.c" ;; esac; done
exec "$(real_cc)" "\$@"
EOS
chmod +x keep.sh
CCCC_NATIVE_CC=$TMP/keep.sh expect_exit 0 "$CCCC" -c packed.c -o packed.o
grep -q '__packed__)) { _Atomic int __cccc_m; } \*)((char \*)' lowered.c ||
    fail "no packed element access"
! grep -q '(void \*)' lowered.c || fail "a packed element is taken for aligned"
echo "ok: packed"
