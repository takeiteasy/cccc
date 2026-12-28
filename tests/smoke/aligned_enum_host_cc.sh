# An aligned enum definition: a native build agrees with the VM where the host
# compiler honours the attribute (clang), and stops with the layout error where
# it ignores it (gcc).
. "$(dirname "$0")/lib.sh"

cat >e.c <<'EOS'
enum __attribute__((aligned(16))) E { A = 42 };
struct S { char c; enum E e; };
struct S s = {1, A};
int main(void) { return _Alignof(enum E) == 16 && sizeof s == 32 ? s.e : 1; }
EOS
cat >probe.c <<'EOS'
enum __attribute__((aligned(16))) E { A };
int main(void) { return _Alignof(enum E); }
EOS

expect_exit 42 "$CCCC" run e.c

# check_host LABEL CC
check_host() {
    expect_exit 0 "$2" -w -o probe probe.c
    ./probe
    if [ $? -eq 16 ]; then
        CCCC_NATIVE_CC=$2 expect_exit 0 "$CCCC" -o e e.c
        expect_exit 42 ./e
        echo "ok: $1 aligns the enum"
    else
        CCCC_NATIVE_CC=$2 expect_fail "$CCCC" -o e e.c
        grep -q 'layout disagreement' err.txt || {
            cat err.txt >&2
            fail "$1 ignores the enum's alignment; the guard should say so"
        }
        echo "ok: $1 ignores the enum's alignment: the guard failed"
    fi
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
