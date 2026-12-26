# The REPL keeps a built-in block pragma together, typed or :load-ed, and a
# :load carries CHECKED_SCOPE to the end of its file.
. "$(dirname "$0")/lib.sh"

API='#pragma cccc comptime include <cccc/reflection.h>'

# session LINE... : runs the lines, leaving out.txt and err.txt.
session() {
    printf '%s\n' "$@" ':quit' >session
    "$CCCC" repl <session >out.txt 2>err.txt || fail "repl exited $?"
}
show() {
    cat session out.txt err.txt >&2
    fail "$1"
}
prints() { grep -qxE ".*\((int|long)\) $1" out.txt || show "no $1"; }
clean() { [ ! -s err.txt ] || show "unexpected diagnostics"; }
says() { grep -q "$1" err.txt || show "no diagnostic '$1'"; }

cat >comptime.c <<'C'
#pragma cccc comptime begin
enum { K = 40 };
Node *k(void) { return MakeIntLiteral(K + 2); }
#pragma cccc comptime end
int value(void) { return k(); }
C
sed 's/comptime end$/end/' comptime.c >short.c
for f in comptime short; do
    session "$API" ":load $f.c" 'value()'
    clean
    prints 42
done

cat >bare.c <<'C'
int before(void) { return 1; }
#pragma cccc comptime
enum { K = 41 };
Node *k(void) { return MakeIntLiteral(K + 1); }
C
printf '#ifdef __CCCC__\n#pragma cccc comptime\n#endif\nenum { K = 41 };\nNode *k(void) { return MakeIntLiteral(K + 1); }\n' >guarded.c
for f in bare guarded; do
    session "$API" ":load $f.c" 'k()'
    clean
    prints 42
done
# At the prompt the bare form ends with its line.
session '#pragma cccc comptime' 'int typed = 6;' 'typed'
prints 6

cat >emit.c <<'C'
#pragma cccc emit begin
int emitted(void)
{ return 42; }
#pragma cccc emit end
C
cat >directives.c <<'C'
#pragma cccc emit begin
#include <stdio.h>
#ifndef NOWHERE
#define NOWHERE 1
#endif
int emitted(void) { return 42; }
#pragma cccc emit end
C
cat >shared.c <<'C'
#pragma cccc shared begin
enum { S = 42 };

struct T { int a; };
#pragma cccc shared end
int emitted(void) { return S; }
C
for f in emit shared; do
    session ":load $f.c" 'emitted()'
    clean
    prints 42
done

cat >suite.c <<'C'
#include <cccc/testing.h>
#pragma cccc suite begin "s"
@test void t(void) { }
#pragma cccc suite end
int after = 42;
C
session ':load suite.c' 'after'
clean
prints 42

cat >reader.c <<'C'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("txt"))]]
Token *txt(const char *s, Reader *r) { return `int from_reader = 42;`; }
#pragma cccc reader txt
it's { free ( text
#if 0
#pragma cccc end
C
session ':load reader.c' 'from_reader'
clean
prints 42

# Typed blocks stay open too, and one in an `#if 0` group does not.
session "$API" '#pragma cccc comptime begin' 'enum { K = 42 };' \
    'Node *k(void) { return MakeIntLiteral(K); }' '#pragma cccc end' 'k()'
clean
prints 42
session '#if 0' '#pragma cccc emit begin' '#endif' '6 * 7'
clean
prints 42

# A block that fails to compile leaves nothing queued.
printf '#pragma cccc comptime begin\nenum { BAD = nope };\n#pragma cccc comptime end\n' >bad.c
session "$API" ':load bad.c' ':load comptime.c' 'value()'
says "undefined variable 'nope'"
[ "$(grep -c 'error:' err.txt)" -eq 1 ] || show "the failed block stayed"
prints 42

for decls in 'int v = nope;' 'int w = 1;
enum { BAD = nope };'; do
    printf '#pragma cccc comptime begin\n%s\n#pragma cccc comptime end\n' \
        "$decls" >bad.c
    session "$API" ':load bad.c' ':load comptime.c' 'value()'
    says "undefined variable 'nope'"
    [ "$(grep -c 'error:' err.txt)" -eq 1 ] || show "the failed block stayed"
    prints 42
done
cat >vars.c <<'C'
#pragma cccc comptime begin
int gv = 42;
#pragma cccc comptime end
#pragma cccc comptime begin
Node *gg(void) { return MakeIntLiteral(gv); }
#pragma cccc comptime end
C
session "$API" ':load vars.c' 'gg()'
clean
prints 42

# :reload of a file with a block, unchanged and edited.
cp comptime.c ed.c
session "$API" ':load ed.c' ':reload ed.c' 'value()'
clean
prints 42
{
    printf '%s\n' "$API" ':load ed.c' 'value()'
    sleep 1
    sed 's/K = 40/K = 50/' comptime.c >ed.c
    printf '%s\n' ':reload ed.c' 'value()' ':quit'
} | "$CCCC" repl >out.txt 2>err.txt || fail "repl exited $?"
prints 52

# CHECKED_SCOPE reaches the rest of a :load-ed file.
scope() { printf '#include <cccc/checked.h>\n' >scope.c && printf '%s\n' "$@" >>scope.c; }
BAD='int f(int *bad) { return 0; }'
refused() {
    "$CCCC" run scope.c >/dev/null 2>&1 && show "run accepts $1"
    session ':load scope.c'
    says "unchecked pointer in a checked region"
}
accepted() {
    session ':load scope.c' '40 + 2'
    clean
    prints 42
}
scope '#pragma CHECKED_SCOPE on' 'int fine = 1;' '' "$BAD"
refused "on"
scope '#pragma CHECKED_SCOPE on' 'int y = nope;' "$BAD"
session ':load scope.c'
says "unchecked pointer in a checked region"
scope '#pragma CHECKED_SCOPE on' '#pragma CHECKED_SCOPE off' "$BAD"
accepted
scope '#pragma CHECKED_SCOPE push' '#pragma CHECKED_SCOPE on' \
    '#pragma CHECKED_SCOPE pop' "$BAD"
accepted
scope '#pragma CHECKED_SCOPE on' '#pragma CHECKED_SCOPE push' \
    '#pragma CHECKED_SCOPE off' '#pragma CHECKED_SCOPE pop' "$BAD"
refused "pop"
# A push is popped in its file, whose entries count as one.
scope '#pragma CHECKED_SCOPE push' 'int fine = 1;'
session ':load scope.c' 'fine + 41'
says "scope.c:2:"
says "never popped in its file"
prints 42
printf '#pragma once\n#pragma CHECKED_SCOPE push\n' >open.h
scope '#include "open.h"' 'int fine = 1;' '#pragma CHECKED_SCOPE pop'
session ':load scope.c'
says "never popped in its file"
says "nothing to pop"
session '#include <cccc/checked.h>' '#pragma CHECKED_SCOPE push' '40 + 2'
says "never popped in its file"
prints 42
# A failed entry takes its own change back.
scope '#pragma CHECKED_SCOPE on' \
    '#if 1' '#pragma CHECKED_SCOPE off' 'int y = nope;' '#endif' "$BAD"
session ':load scope.c'
says "unchecked pointer in a checked region"
# Initializers typed at the prompt are judged too.
session '#include <cccc/checked.h>' 'char raw[8];' \
    '@checked int *p @single = (int *)raw;' '40 + 2'
says "a cast to a pointer type in a checked region"
prints 42
# Neither the next file nor the prompt inherits it.
scope '#pragma CHECKED_SCOPE on'
printf '%s\n' "$BAD" >plain.c
session ':load scope.c' ':load plain.c' 'int g(int *p) { return 0; }' '40 + 2'
clean
prints 42

# Directives in an emit block are for lowered C: they are not run here.
session ':load directives.c' 'emitted()' '#pragma cccc emit begin' \
    '#define TYPED 1' 'int typed = 41;' '#pragma cccc emit end' 'typed' 'TYPED'
prints 42
prints 41
says "undefined variable 'TYPED'"
printf '%s\n' '#include <stdio.h>' 'int main(void) { return emitted(); }' \
    >>directives.c
printf '%s\n' 'break main' continue 'reload directives.c' continue >session
"$CCCC" debug directives.c <session >out.txt 2>err.txt
[ $? -eq 42 ] || show "reload of an emit block with directives"
grep -q 'reloaded directives.c: 0 changed' out.txt || show "no reload"
exit 0
