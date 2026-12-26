# cccc debug: constructors, exit handlers and destructors run once each, and
# breakpoints stop in the ones that run after main.
. "$(dirname "$0")/lib.sh"

session() {
    file=$1
    shift
    printf '%s\n' "$@" >session
    rc=0
    "$CCCC" debug "$file" <session >out.txt 2>&1 || rc=$?
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
# hits LINE N: the program printed LINE N times.
hits() {
    n=$(grep -cE "^(\(cccc-dbg\) )?$1\$" out.txt || true)
    [ "$n" = "$2" ] || { cat out.txt >&2; fail "'$1' on $n lines, not $2"; }
}

cat >all.c <<'E2'
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
__attribute__((constructor)) void ctor(void) { puts("RAN ctor"); }
__attribute__((destructor)) void dtor(void) { puts("RAN dtor"); }
void bye(void) { puts("RAN bye"); }
void slot(void *p) { puts(p ? "RAN slot" : "no slot"); }
int main(int argc, char **argv) {
    tss_t key;
    tss_create(&key, slot);
    tss_set(key, &key);
    atexit(bye);
    puts("RAN main");
    if (argc > 1)
        exit(42);
#ifdef THREAD_END
    thrd_exit(0);
#endif
    return 42;
}
E2
session all.c continue
[ "$rc" = 42 ] || { cat out.txt >&2; fail "exit $rc"; }
for f in ctor main bye dtor; do hits "RAN $f" 1; done

session all.c 'break bye' 'break dtor' continue bt continue bt continue
[ "$rc" = 42 ] || { cat out.txt >&2; fail "exit $rc with breakpoints"; }
has '#0  bye'
has '#0  dtor'
for f in ctor main bye dtor; do hits "RAN $f" 1; done

{ echo '#define THREAD_END'; cat all.c; } >end.c
session end.c continue
for f in ctor main slot bye dtor; do hits "RAN $f" 1; done
