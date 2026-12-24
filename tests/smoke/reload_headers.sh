# Reloading a header by name reloads every file that includes it, whatever it
# holds, in the debugger and for files a REPL loaded.
. "$(dirname "$0")/lib.sh"

# headers N SUFFIX: headers that make every value N, named *SUFFIX.
headers() {
    cat >ct.h$2 <<C
#pragma once
#include <cccc/reflection.h>
[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral($1); }
C
    printf '#pragma once\n#define MACRO %s\n' $1 >inner.h$2
    cat >mixed.h$2 <<C
#pragma once
#include <cccc/reflection.h>
#include "inner.h"
[[cccc::comptime]] Node *mixed(void) { return MakeIntLiteral($1); }
static int plain(void) { return $1; }
C
    printf 'enum { ONLY = %s };\n' $1 >only.h$2
}

# reads OUT WANT NAME: the lines `v=...` of OUT.
reads() {
    got=$(grep -o 'v=[0-9 ]*' $1 | cut -d= -f2 | tr '\n' '/')
    [ "$got" = "$2" ] || { cat $1 >&2; fail "$3: got $got, want $2"; }
}

cat >b.c <<'C'
#include "ct.h"
int other(void) { return ct(); }
C
cat >a.c <<'C'
#include "ct.h"
#include "mixed.h"
#pragma cccc comptime include "only.h"
#include <stdio.h>
#include <stdlib.h>
[[cccc::comptime]] Node *only(void) { return MakeIntLiteral(ONLY); }
int other(void);
static int a_ct(void) { return ct(); }
static int a_macro(void) { return MACRO; }
static int a_mixed(void) { return mixed(); }
static int a_only(void) { return only(); }
static void stop(void) {}
int main(void) {
    for (int i = 0; i < 2; i++) {
        printf("v=%d %d %d %d %d %d\n", a_ct(), a_macro(), a_mixed(), plain(),
               a_only(), other());
        fflush(stdout);
        system("for h in ct inner mixed only; do cp $h.h2 $h.h; done");
        stop();
    }
    return 42;
}
C

for header in ct inner mixed only; do
    headers 1
    headers 2 2
    for h in ct inner mixed only; do
        [ $h = $header ] || cp $h.h $h.h2
    done
    printf '%s\n' 'break stop' continue "reload $header.h" continue continue quit |
        "$CCCC" debug a.c b.c >out.txt 2>&1
    [ $? -eq 42 ] || { cat out.txt >&2; fail "$header.h: the program failed"; }
    case $header in
        ct) want='2 1 1 1 1 2' files='a.c b.c' ;;
        inner) want='1 2 1 1 1 1' files='a.c' ;;
        mixed) want='1 1 2 2 1 1' files='a.c' ;;
        only) want='1 1 1 1 2 1' files='a.c' ;;
    esac
    reads out.txt "1 1 1 1 1 1/$want/" "$header.h"
    got=$(grep -o 'reloaded [^:]*' out.txt | cut -d' ' -f2 | tr '\n' ' ')
    [ "$got" = "$files " ] || { cat out.txt >&2; fail "$header.h reloaded $got"; }
done

# One file is refused; the other still reloads.
headers 1
headers 2 2
cat >c.c <<'C'
#include "inner.h"
int size(void) { return MACRO; }
#if MACRO == 2
int broken = nope;
#endif
C
cat >d.c <<'C'
#include "inner.h"
#include <stdio.h>
#include <stdlib.h>
int size(void);
static int mine(void) { return MACRO; }
static void stop(void) {}
int main(void) {
    system("cp inner.h2 inner.h");
    stop();
    printf("v=%d %d\n", mine(), size());
    return 42;
}
C
printf '%s\n' 'break stop' continue 'reload inner.h' continue quit |
    "$CCCC" debug c.c d.c >out.txt 2>&1
[ $? -eq 42 ] || { cat out.txt >&2; fail "a refused file: the program failed"; }
reads out.txt '2 1/' 'a refused file'
grep -q "undefined variable 'nope'" out.txt || fail "no error for the refused file"

# A header that was refused reloads its includers again once it is fixed.
echo '#define V 1' >v.h
printf '#include "v.h"\nint size(void) { return V; }\n' >e.c
cat >g.c <<'C'
#include "v.h"
#include <stdio.h>
#include <stdlib.h>
int size(void);
static int mine(void) { return V; }
static void stop(void) {}
int main(void) {
    system("echo '#define V nope' >v.h");
    stop();
    system("echo '#define V 3' >v.h");
    stop();
    printf("v=%d %d\n", mine(), size());
    return 42;
}
C
printf '%s\n' 'break stop' continue 'reload v.h' continue 'reload v.h' continue quit |
    "$CCCC" debug e.c g.c >out.txt 2>&1
[ $? -eq 42 ] || { cat out.txt >&2; fail "a fixed header: the program failed"; }
[ "$(grep -c "undefined variable 'nope'" out.txt)" -eq 2 ] ||
    fail "the broken header was not refused twice"
reads out.txt '3 3/' 'a fixed header'

# The same names in a REPL. `system` edits the headers between the lines.
headers 1
headers 2 2
cat >f.c <<'C'
#include "mixed.h"
#include "ct.h"
#pragma cccc comptime include "only.h"
[[cccc::comptime]] Node *only(void) { return MakeIntLiteral(ONLY); }
int f(void) { return ct() * 1000 + MACRO * 100 + plain() * 10 + only(); }
C
cat >session <<'C'
int system(const char *);
int printf(const char *, ...);
:load ct.h
:load f.c
printf("v=%d %d\n", ct(), f())
system("cp ct.h2 ct.h")
:reload ct.h
printf("v=%d %d\n", ct(), f())
system("cp inner.h2 inner.h")
:reload inner.h
printf("v=%d\n", f())
system("cp mixed.h2 mixed.h; cp only.h2 only.h")
:reload only.h
printf("v=%d\n", f())
:reload absent.h
:reload session
C
"$CCCC" repl <session >out.txt 2>err.txt || fail "the REPL exited $?"
reads out.txt '1 1111/2 2111/2211/2222/' 'the REPL'
grep -qF "cannot open 'absent.h'" err.txt || fail "absent.h: no error"
grep -qF "'session' is not a file of this program" err.txt ||
    fail "a file never read: no error"

# A file whose first entry fails is still one the session loaded.
printf '#error first\n#include "ct.h"\nint g(void) { return ct(); }\n' >bad.c
printf '%s\n' ':load bad.c' 'int system(const char *);' \
    'system("grep -v error bad.c >x.c; cp x.c bad.c")' \
    ':reload ct.h' 'g()' >session
"$CCCC" repl <session >out.txt 2>err.txt || fail "the REPL exited $?"
grep -q 'reloaded bad.c' out.txt || { cat out.txt err.txt >&2; fail "bad.c was not reloaded"; }
exit 0
