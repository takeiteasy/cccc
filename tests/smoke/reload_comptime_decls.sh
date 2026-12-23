#!/bin/sh
# A reload applies edits to what comptime code reads: declarations and #defines
# in comptime blocks, file-scope #defines, and the headers they include.
. "$(dirname "$0")/lib.sh"

# program N DECL BODY: N.c holds DECL in a comptime block and a comptime
# function returning BODY, and prints it before and after each reload.
program() {
    cat >"$1.c" <<EOF
#include <cccc/reflection.h>
#include <stdio.h>
#include <unistd.h>
static void stop(void) {}
static void swap(void) { rename("next.c", "$1.c"); rename("next.h", "h.h"); }
#pragma cccc comptime begin
$2
#pragma cccc comptime end
[[cccc::comptime]] Node *first(void) { return MakeIntLiteral($3); }
int value(void) { return first(); }
int main(void) {
    for (int i = 0; i < 3; i++) {
        printf("value=%d\n", value());
        fflush(stdout);
        swap();
        stop();
    }
    return 42;
}
EOF
}

# session FILE: reload FILE at each stop.
session() {
    printf '%s\n' "break stop" "continue" "reload $1" "continue" "reload $1" \
        "continue" "reload $1" "continue" "quit" |
        "$CCCC" debug ${2:-$1} >out.txt 2>&1
}

values() {
    grep -o 'value=[0-9][0-9]*' out.txt | cut -d= -f2 | tr '\n' ' '
}

# check NAME WANT
check() {
    [ "$(values)" = "$2 " ] || { cat out.txt >&2; fail "$1: got $(values), want $2"; }
}

# case NAME OLD_DECL NEW_DECL OLD_BODY NEW_BODY WANT
edit() {
    program t "$3" "$5"
    cp t.c next.c
    mv next.c keep.c
    program t "$2" "$4"
    mv keep.c next.c
    session t.c
    check "$1" "$6"
}

edit enum 'enum { K = 21 };' 'enum { K = 7 };' K K "21 7 7"
edit enum-fn 'enum { K = 21 };' 'enum { K = 7 };' K K+1 "21 8 8"
edit define '#define K 21' '#define K 7' K K "21 7 7"
edit define-fn '#define K 21' '#define K 7' K K+1 "21 8 8"
edit typedef 'typedef char T[21];' 'typedef char T[7];' 'sizeof(T)' 'sizeof(T)' "21 7 7"
edit struct 'struct S { char a[21]; };' 'struct S { char a[7]; };' \
    'sizeof(struct S)' 'sizeof(struct S)' "21 7 7"
grep -q "comptime declarations changed" out.txt || fail "no note"

# The text is unchanged: nothing is rebuilt.
edit same 'enum { K = 21 };' 'enum { K = 21 };' K K "21 21 21"
grep -q "comptime" out.txt && { cat out.txt >&2; fail "an unchanged file rebuilt"; }
grep -q "0 changed" out.txt || fail "an unchanged file changed functions"

# A file-scope #define outside any comptime block.
program t '' N
sed -i.bak 's/^static void stop/#define N 21\nstatic void stop/' t.c
sed 's/#define N 21/#define N 7/' t.c >next.c
session t.c
check file-define "21 7 7"

# A header the comptime block includes.
echo 'enum { K = 21 };' >h.h
program t '#include "h.h"' K
cp t.c next.c
echo 'enum { K = 7 };' >next.h
session t.c
check header "21 7 7"

# A declaration edit, then an edit of the function alone.
program t 'enum { K = 7 };' K+1
mv t.c third.c
program t 'enum { K = 7 };' K
mv t.c second.c
program t 'enum { K = 21 };' K
mv second.c next.c
sed -i.bak 's/static void swap(void) {/static void swap(void) { static int n; if (n++) rename("third.c", "t.c"); else /; s/rename("next.h", "h.h"); }/rename("next.h", "h.h"); }/' t.c
sed -i.bak 's/static void swap(void) {.*/static void swap(void) { static int n; rename(n++ ? "third.c" : "next.c", "t.c"); }/' t.c next.c third.c
session t.c
check decl-then-fn "21 7 8"

# A refused reload, then a good one.
program t 'enum { K = 7 };' K
mv t.c third.c
program t 'enum { K = 7 };' missing
mv t.c second.c
program t 'enum { K = 21 };' K
mv second.c next.c
sed -i.bak 's/static void swap(void) {.*/static void swap(void) { static int n; rename(n++ ? "third.c" : "next.c", "t.c"); }/' t.c next.c third.c
session t.c
check refused-then-good "21 21 7"

# Two inputs sharing a header, each reloaded after it changes.
two() {
    cat >"$1.c" <<EOF
#include <cccc/reflection.h>
#pragma cccc comptime begin
$2
#pragma cccc comptime end
[[cccc::comptime]] Node *$1_first(void) { return MakeIntLiteral(K); }
int $1_value(void) { return $1_first(); }
EOF
}
cat >main.c <<'EOF'
#include <stdio.h>
#include <unistd.h>
int a_value(void);
int b_value(void);
static void stop(void) {}
int main(void) {
    printf("value=%d\n", a_value() * 100 + b_value());
    fflush(stdout);
    rename("next.h", "h.h");
    stop();
    printf("value=%d\n", a_value() * 100 + b_value());
    return 42;
}
EOF
for order in "a b" "b a"; do
    printf '#pragma once\nenum { K = 21 };\n' >h.h
    printf '#pragma once\nenum { K = 7 };\n' >next.h
    two a '#include "h.h"'
    two b '#include "h.h"'
    set -- $order
    printf '%s\n' "break stop" "continue" "reload $1.c" "reload $2.c" \
        "continue" "quit" | "$CCCC" debug a.c b.c main.c >out.txt 2>&1
    check "shared header, $order" "2121 707"
done

# Both inputs write the same declaration; one edits its copy.
two a 'enum { K = 21 };'
cat >b.c <<'EOF'
#include <cccc/reflection.h>
#pragma cccc comptime begin
enum { K = 21 };
#pragma cccc comptime end
[[cccc::comptime]] Node *b_first(void) { return MakeIntLiteral(K); }
int b_value(void) { return b_first(); }
EOF
sed 's/int a_value.*/&/' a.c >a.keep
two a 'enum { J = 7 };'
sed 's/MakeIntLiteral(K)/MakeIntLiteral(J)/' a.c >a.new
mv a.keep a.c
sed 's/rename("next.h", "h.h");/rename("a.new", "a.c");/' main.c >m2.c
printf '%s\n' "break stop" "continue" "reload a.c" "continue" "quit" |
    "$CCCC" debug a.c b.c m2.c >out.txt 2>&1
check "one copy edited" "2121 721"

# A comptime variable whose declaration and layout stay keeps its value; one
# whose layout an edit changes is initialized again.
kept() {
    program t "$1
[[cccc::comptime]] int two(void) { return 2; }
$2" "$3"
}
kept 'enum { K = 21 };' '[[cccc::comptime]] int v = K + two();' v
mv t.c keep.c
kept 'enum { K = 7 };' '[[cccc::comptime]] int v = K + two();' v
mv t.c next.c
mv keep.c t.c
session t.c
check kept-value "23 23 23"

s='[[cccc::comptime]] struct S s = {.a = 1, .b = two() + 40};'
kept 'struct S { int a; int b; };' "$s" s.b
mv t.c keep.c
kept 'struct S { int a; int pad; int b; };' "$s" s.b
mv t.c next.c
mv keep.c t.c
session t.c
check moved-layout "42 42 42"

# A const variable keeps its value across a rebuild as any other does.
kept 'enum { K = 21 };' '[[cccc::comptime]] const int v = K + two();' v
mv t.c keep.c
kept 'enum { K = 7 };' '[[cccc::comptime]] const int v = K + two();' v
mv t.c next.c
mv keep.c t.c
session t.c
check const-kept "23 23 23"

# A reload that cannot read a comptime header, then one that can.
echo 'enum { K = 21 };' >h.h
program t '#include "h.h"' K
sed 's/#include "h.h"/#include "gone.h"/' t.c >bad.c
cp t.c good.c
sed -i.bak 's/static void swap(void) {.*/static void swap(void) { static int n; if (n++) { rename("next.h", "h.h"); rename("good.c", "t.c"); } else rename("bad.c", "t.c"); }/' t.c bad.c good.c
echo 'enum { K = 7 };' >next.h
session t.c
check missing-header "21 21 7"

# A header that is comptime as a whole stays queued across reloads.
printf '#pragma cccc comptime\nenum { W = 21 };\n' >w.h
program t '' W
sed -i.bak 's/^static void stop/#include "w.h"\nstatic void stop/' t.c
sed 's/MakeIntLiteral(W)/MakeIntLiteral(W+1)/' t.c >next.c
sed -i.bak 's/static void swap(void) {.*/static void swap(void) { rename("next.c", "t.c"); }/' t.c next.c
session t.c
check whole-header "21 22 22"

# A kept variable whose layout changed is initialized again, by an initializer
# that still sees the file's names.
program t 'struct S { int a; int b; };
[[cccc::comptime]] struct S s = {.a = 1, .b = 40};' 0
sed -i.bak 's/^static void stop/typedef long Num;\nint helper(void) { return 2; }\nstatic void stop/' t.c
sed -i.bak 's/return MakeIntLiteral(0);/return Quote("helper() + (int)sizeof(Num) - 8 + $1", MakeIntLiteral(s.b));/' t.c
sed 's/int a; int b;/int a; int pad; int b;/' t.c >next.c
session t.c
check moved-with-runtime-names "42 42 42"

# --watch notices a header that only the comptime pass reads.
cat >w.c <<'EOF'
#include <cccc/reflection.h>
#include <stdio.h>
#include <unistd.h>
#pragma cccc comptime begin
#include "h.h"
#pragma cccc comptime end
[[cccc::comptime]] Node *first(void) { return MakeIntLiteral(K); }
int value(void) { return first(); }
int main(void) {
    FILE *f = fopen("h.h", "w");
    fputs("enum { K = 7 };\n", f);
    fclose(f);
    for (int i = 0; i < 100 && value() != 7; i++)
        usleep(100000);
    printf("value=%d\n", value());
    fflush(stdout);
    _exit(42);
}
EOF
echo 'enum { K = 21 };' >h.h
"$CCCC" run --watch w.c >out.txt 2>&1
got=$?
[ "$got" = 42 ] || { cat out.txt >&2; fail "watch: exit $got"; }
check "watch header" "7"

cat >m3.c <<'EOF'
#include <stdio.h>
#include <unistd.h>
int a_value(void);
int b_value(void);
static void stop(void) {}
int main(void) {
    rename("a.new", "a.c");
    stop();
    rename("b.new", "b.c");
    stop();
    printf("value=%d\n", a_value() * 100 + b_value());
    return 42;
}
EOF
printf '#pragma once\nenum { K = 21 };\n' >h.h
two a '#include "h.h"'
two b '#include "h.h"'
printf 'int a_value(void) { return 1; }\n' >a.new
sed 's/MakeIntLiteral(K)/MakeIntLiteral(K+1)/' b.c >b.new
printf '%s\n' "break stop" continue "reload a.c" continue "reload b.c" \
    continue quit | "$CCCC" debug a.c b.c m3.c >out.txt 2>&1
check "header dropped by one input" "122"

# The comptime block in the shared header itself: each input queues the
# header's own lines.
shared() {
    printf '#pragma once\n#pragma cccc comptime begin\nenum { K = %s };\n#pragma cccc comptime end\n' "$1" >"$2"
}
for order in "a b" "b a"; do
    shared 21 h.h
    shared 7 next.h
    two a '' && sed -i.bak '/pragma cccc comptime/d; s/^#include <cccc\/reflection.h>/&\n#include "h.h"/' a.c
    two b '' && sed -i.bak '/pragma cccc comptime/d; s/^#include <cccc\/reflection.h>/&\n#include "h.h"/' b.c
    set -- $order
    printf '%s\n' "break stop" "continue" "reload $1.c" "reload $2.c" \
        "continue" "quit" | "$CCCC" debug a.c b.c main.c >out.txt 2>&1
    check "header block, $order" "2121 707"
done
shared 21 h.h
two a '' && sed -i.bak '/pragma cccc comptime/d; s/^#include <cccc\/reflection.h>/&\n#include "h.h"/' a.c
two b '' && sed -i.bak '/pragma cccc comptime/d; s/^#include <cccc\/reflection.h>/&\n#include "h.h"/' b.c
printf 'int a_value(void) { return 1; }\n' >a.new
sed 's/MakeIntLiteral(K)/MakeIntLiteral(K+1)/' b.c >b.new
printf '%s\n' "break stop" continue "reload a.c" "reload a.c" continue \
    "reload b.c" continue quit | "$CCCC" debug a.c b.c m3.c >out.txt 2>&1
check "header block dropped by one input" "122"

# A reload that fails while preprocessing the file, then a good one.
program t 'enum { K = 21 };' K
cp t.c good.c
sed 's/enum { K = 21 };/enum { K = 7 };/' t.c >next.c
sed 's/^static void stop/#include "gone.h"\nstatic void stop/' next.c >bad.c
sed -i.bak 's/static void swap(void) {.*/static void swap(void) { static int n; rename(n++ ? "next.c" : "bad.c", "t.c"); }/' t.c bad.c next.c
session t.c
check failed-preprocess "21 21 7"

# An unchanged file in the REPL rebuilds nothing.
cat >u.c <<'EOF'
#include <cccc/reflection.h>
[[cccc::comptime]] Node *u_first(void) { return MakeIntLiteral(7); }
int value(void) { return u_first(); }
EOF
printf '%s\n' ':load u.c' ':reload u.c' \
    '[[cccc::comptime]] Node *g(void) { return MakeIntLiteral(1); }' 'g()' \
    ':reload u.c' ':quit' | "$CCCC" repl >out.txt 2>&1
[ "$(grep -c '0 changed' out.txt)" = 2 ] ||
    { cat out.txt >&2; fail "unchanged repl :reload"; }

# REPL :reload.
cat >r.c <<'EOF'
#include <cccc/reflection.h>
#define N 1
[[cccc::comptime]] Node *first(void) { return MakeIntLiteral(N); }
int value(void) { return first(); }
EOF
{
    printf '%s\n' ':load r.c' 'value()'
    sleep 1
    sed -i.bak 's/#define N 1/#define N 7/' r.c
    printf '%s\n' ':reload r.c' 'value()' ':quit'
} | "$CCCC" repl >out.txt 2>&1
grep -q '(int) 7' out.txt || { cat out.txt >&2; fail "repl :reload"; }
exit 0
