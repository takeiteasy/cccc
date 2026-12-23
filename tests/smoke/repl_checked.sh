# Function passes run on what a live session defines and reloads, so checked
# pointers are checked there too.
. "$(dirname "$0")/lib.sh"

# The output of a session fed the lines on stdin.
session() {
    "$CCCC" repl "$@" >out.txt 2>&1 || {
        cat out.txt >&2
        fail "repl $* exited $?"
    }
}
expect() {
    grep -q "$1" out.txt || {
        cat out.txt >&2
        fail "missing '$1': $2"
    }
}
# $1 violations were reported, and no failed line printed a value.
violations() {
    n=$(grep -c 'CHECKED BOUNDS VIOLATION' out.txt)
    [ "$n" = "$1" ] || {
        cat out.txt >&2
        fail "$n violations, want $1: $2"
    }
    grep -q '^(int) 99$' out.txt || {
        cat out.txt >&2
        fail "the session did not carry on: $2"
    }
}

session <<'C'
#include <cccc/checked.h>
int buf[4] = {1, 2, 3, 4};
int *p @array @count(2) = buf;
p[1]
p[2]
int at(int i) { int *q @array @count(2) = buf; return q[i]; }
at(3)
int later(int); int later(int i) { return p[i]; }
later(2)
int x = 1; p[x + 8]
99
C
violations 4 "typed at the prompt"
expect '^(int) 2$' "an access inside the bounds"

session <<'C'
#include <cccc/checked.h>
int two[2];
void sink(int *s @array @count(n), int n) {}
sink(two, 2)
sink(two, 8)
int * @array @count(n) head(int n) { return two; }
head(3)
int *t @array @count(3);
t = two
99
C
violations 3 "bounds claimed at the prompt"

session <<'C'
#include <cccc/checked.h>
int a _Checked[3] = {1, 2, 3};
a[2]
int i = 3; a[i] = 1;
int f(int k) { int m[2][4] @array = {0}; return m[k][0]; }
f(2)
99
C
violations 2 "checked arrays"

session <<'C'
#include <cccc/checked.h>
int m[2][4] @array = {0};
int f(int k) { int (*r)[4] = m; int *q = r[0]; return q[k]; }
f(3)
f(4)
int a _Checked[3] = {0};
int g(int k) { int (*p)[3] = &a; return (*p)[k]; }
g(3)
99
C
violations 2 "pointers to arrays"

session <<'C'
#include <cccc/checked.h>
#include <string.h>
char small[4];
strcpy(small, "abc")
strcpy(small, "abcd")
memset(small, 0, 5)
99
C
violations 2 "libc calls at the prompt"

# A line that fails takes back the pass it registered, and a later include
# registers it again.
printf '%s\n' '#include <cccc/checked.h>' 'int broken = undefined_name;' >bad.h
session <<'C'
#include "bad.h"
#include <cccc/checked.h>
int buf[2];
int *p @array @count(2) = buf;
p[5]
99
C
violations 1 "after a failed line"
expect 'undefined' "the include that fails"

cat >lib.h.c <<'C'
#include <cccc/checked.h>
int buf[4] = {1, 2, 3, 4};
int at(int i) {
    int *p @array @count(2) = buf;
    return p[i] + 0;
}
C
{
    echo ':load lib.h.c'
    echo 'at(1)'
    sleep 1
    sed 's/+ 0/+ 100/' lib.h.c >next && mv next lib.h.c
    echo ':reload lib.h.c'
    echo 'at(1)'
    echo 'at(3)'
    echo '99'
} | session
expect '^(int) 102$' "the reload was applied"
violations 1 "after :reload"

printf 'int *p @array @count(2) = 0;\np[5]\n99\n' >lines
session --plugin=checked <lines
violations 1 "--plugin=checked"

echo 'int from_plugin(void) { return 9; }' >plug.c
echo 'from_plugin()' | session --plugin=./plug.c
expect '^(int) 9$' "a plugin of the user's"

session <<'C'
#include <cccc/reflection.h>
[[cccc::comptime]] void u(void) {}
[[cccc::comptime]] void install(void) { RegisterPass(PASS_UNIT, __cccc_reflect(u)); }
install();
99
C
expect 'unit passes do not run in the REPL' "a unit pass"

# A comptime call in a definition that fills in a prototype.
session <<'C'
#include <cccc/reflection.h>
[[cccc::comptime]] Node *five(void) { return MakeIntLiteral(5); }
int f(int);
int f(int x) { return x + five(); }
f(1)
C
expect '^(int) 6$' "a prototype's definition"

# The debugger's fix keeps the checks.
cat >dbg.c <<'C'
#include <cccc/checked.h>
int buf[4] = {1, 2, 3, 4};
int at(int i) {
    int *p @array @count(4) = buf;
    return p[i];
}
int main(void) { return at(3); }
C
printf '%s\n' 'break main' c 'fix at' \
    'int at(int i) { int *p @array @count(2) = buf; return p[i]; }' '' c q |
    "$CCCC" debug dbg.c >out.txt 2>&1
expect 'CHECKED BOUNDS VIOLATION' "after fix"
