#!/bin/sh
# Pointers to the functions the VM lowers to opcodes: with libraries linked, in
# comptime code, and in a native build that keeps the host compiler's warnings.
. "$(dirname "$0")/lib.sh"

cat >jump.c <<'EOF'
#include <setjmp.h>
static void (*kept)(jmp_buf, int) = longjmp;
int main(void) {
    jmp_buf jb;
    void (*local)(jmp_buf, int) = longjmp;
    volatile int step           = 0;
    if (setjmp(jb) == 0 || step < 2) {
        if (step++ == 0)
            local(jb, 1);
        else
            kept(jb, 1);
    }
    return 42;
}
EOF
for flags in "" -lc -lm; do
    "$CCCC" run $flags jump.c >out.txt 2>&1
    got=$?
    [ "$got" = 42 ] || { cat out.txt >&2; fail "run $flags: exit $got"; }
done
for cc in clang gcc gcc-16 /opt/homebrew/bin/gcc-16; do
    command -v "$cc" >/dev/null || continue
    CCCC_NATIVE_CC=$cc "$CCCC" -o jump jump.c >out.txt 2>&1 ||
        { cat out.txt >&2; fail "native $cc"; }
    grep -q 'warning:' out.txt && { cat out.txt >&2; fail "native $cc warns"; }
    ./jump
    got=$?
    [ "$got" = 42 ] || fail "native $cc: exit $got"
done

cat >ct.c <<'EOF'
#include <cccc/reflection.h>
#pragma cccc comptime begin
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
static volatile int hit;
static void on_signal(int s) { hit = s; }
[[cccc::comptime]] Node *jumps(void) {
    jmp_buf jb;
    void (*local)(jmp_buf, int)         = longjmp;
    static void (*kept)(jmp_buf, int)   = longjmp;
    static int (*send)(int)             = raise;
    volatile int step                   = 0;
    if (setjmp(jb) == 0 || step < 2) {
        if (step++ == 0)
            local(jb, 1);
        else
            kept(jb, 1);
    }
    signal(SIGTERM, on_signal);
    send(SIGTERM);
    return MakeIntLiteral(hit == SIGTERM ? 42 : 1);
}
#pragma cccc comptime end
int main(void) { return jumps(); }
EOF
"$CCCC" run ct.c >out.txt 2>&1
got=$?
[ "$got" = 42 ] || { cat out.txt >&2; fail "comptime pointers: exit $got"; }

cat >dl.c <<'EOF'
#include <cccc/reflection.h>
#pragma cccc comptime begin
#include <dlfcn.h>
#include <stddef.h>
[[cccc::comptime]] Node *opens(void) {
    static void *(*open_lib)(const char *, int) = dlopen;
    return MakeIntLiteral(open_lib(NULL, RTLD_NOW) ? 42 : 1);
}
#pragma cccc comptime end
int main(void) { return opens(); }
EOF
"$CCCC" run --comptime-allow=all dl.c >out.txt 2>&1
got=$?
[ "$got" = 42 ] || { cat out.txt >&2; fail "comptime dlopen pointer: exit $got"; }
"$CCCC" run dl.c >out.txt 2>&1 && fail "comptime dlopen pointer ran unallowed"
grep -q "comptime call to .dlopen. denied" out.txt || { cat out.txt >&2; fail "no dlopen denial"; }
# A comptime pointer held in a static outlives the code a reload rebuilds.
cat >kept.c <<'EOF'
#include <cccc/reflection.h>
#include <stdio.h>
static void stop(void) {}
#pragma cccc comptime begin
#include <setjmp.h>
enum { K = 1 };
[[cccc::comptime]] int go(void) {
    static void (*jump)(jmp_buf, int) = longjmp;
    jmp_buf jb;
    if (setjmp(jb) == 0)
        jump(jb, 1);
    return K;
}
[[cccc::comptime]] Node *first(void) { return MakeIntLiteral(go() + 40); }
#pragma cccc comptime end
int value(void) { return first(); }
int main(void) {
    printf("value=%d\n", value());
    rename("next.c", "kept.c");
    stop();
    printf("value=%d\n", value());
    return 42;
}
EOF
sed 's/go() + 40/go() + 41/' kept.c >next.c
printf '%s\n' "break stop" continue "reload kept.c" continue quit |
    "$CCCC" debug kept.c >out.txt 2>&1
grep -q 'value=42' out.txt || { cat out.txt >&2; fail "kept comptime pointer"; }

# The same across REPL entries.
printf '%s\n' '#include <signal.h>' 'int hit;' 'void h(int s) { hit = s; }' \
    'int (*r)(int);' 'signal(SIGTERM, h);' 'r = raise;' \
    'int pad(int a) { return a * a + 7; }' 'r(SIGTERM)' 'hit + 27' ':quit' |
    "$CCCC" repl >out.txt 2>&1
grep -q '(int) 42' out.txt || { cat out.txt >&2; fail "repl pointer"; }

exit 0
