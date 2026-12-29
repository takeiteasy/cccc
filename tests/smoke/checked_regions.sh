# Checked regions: what a region refuses, each case as its own program.
. "$(dirname "$0")/lib.sh"

HEADER='#include <cccc/checked.h>
#include <stdlib.h>'

# refused PATTERN SOURCE: SOURCE does not compile, and says PATTERN.
refused() {
    printf '%s\n%s\nint main(void) { return 42; }\n' "$HEADER" "$2" >bad.c
    expect_fail "$CCCC" run bad.c
    grep -q "$1" err.txt || {
        cat err.txt >&2
        fail "expected '$1' from: $2"
    }
}
# accepted SOURCE
accepted() {
    printf '%s\n%s\nint main(void) { return 42; }\n' "$HEADER" "$1" >good.c
    "$CCCC" run good.c >out.txt 2>err.txt
    got=$?
    [ "$got" -eq 42 ] || {
        cat err.txt >&2
        fail "refused ($got): $1"
    }
}

pointer="an unchecked pointer in a checked region"
array="an unchecked array in a checked region"
bounds="no bounds in a checked region"
cast="a cast to a pointer type in a checked region"
moved="an unchecked pointer becomes checked"
literal="an unchecked array literal"

# Declarations.
refused "$pointer" '@checked int *g;'
refused "$pointer" '@checked void f(void) { int *p; }'
refused "$pointer" '@checked void f(int *p) { }'
refused "$pointer" 'void f(int *p) _Checked { }'
refused "$pointer" '_Checked int f(int *p);'
refused "$pointer" '@checked int *f(void);'
refused "$pointer" '@checked int f(int *);'
accepted '@checked int f(int, int);'
refused "$pointer" '@checked struct s { int *m; } v;'
refused "$pointer" '@checked int * a _Checked[2];'
refused "$pointer" '@checked void f(int * @single p) { auto q = p; }'
refused "$pointer" '@checked void f(int n) { for (int *p = 0; n; n--) { } }'
refused "$array" '@checked int a[3];'
refused "$array" '@checked void f(void) { int a[3]; }'
refused "$array" '@checked void f(void) { static int a[3]; }'
refused "$array" '@checked void f(void) { char s[] = "hi"; }'
refused "$array" '@checked struct s { int n; int m[]; } *v @single;'
refused "$array" 'typedef int Row[3];
@checked Row r;'
refused "$bounds" '@checked int * @array g;'
refused "$bounds" '@checked void f(int * @ntarray p) { }'
refused "$bounds" '@checked void f(int p[] @array) { }'

# Casts.
refused "$cast" '@checked void f(int * @single p) { (void)(char *)p; }'
refused "$cast" '@checked void f(long n) { (void)(int *)n; }'
refused "$cast" '#define AS(p) ((char *)(p))
@checked void f(int * @single p) { (void)AS(p); }'

# Conversions.
refused "$moved" 'int *raw(void);
@checked void f(void) { int * @single p = raw(); }'
refused "$moved" 'int *raw(void);
@checked void f(int * @single p) { p = raw(); }'
refused "$moved" 'int *raw(void);
void take(int * @single p);
@checked void f(void) { take(raw()); }'
refused "$moved" 'int *raw(void);
@checked int * @single f(void) { return raw(); }'
refused "$moved" 'void *(*get)(size_t);
@checked void f(void) { int * @single p = get(4); }'
refused "$cast" 'void *(*get)(size_t);
@checked void f(void) { int * @single p = (int *)get(4); }'
refused "$moved" 'int *raw(void);
@checked void f(int c, int * @single q) { int * @single p = c ? q : raw(); }'
refused "$moved" 'struct s { int * @single m; };
int *raw(void);
@checked void f(void) { struct s v = { raw() }; }'
refused "$literal" '@checked int f(void) { return (int[2]){1, 2}[0]; }'

# Initializers of static storage, which are data by the time a pass runs.
statics='char raw[8];
int num;
struct s { int *m @single; };'
refused "$cast" "$statics
@checked int *p @single = (int *)raw;"
refused "$cast" "$statics
@checked int *p @single = (int *)raw + 1;"
refused "$cast" '@checked int *p @single = (int *)4096;'
refused "$cast" "$statics
@checked void f(void) { static int *p @single = (int *)raw; }"
refused "$cast" "$statics
@checked struct s v = { (int *)raw };"
refused "$cast" "$statics
@checked int * @single v _Checked[2] = { 0, (int *)raw };"
refused "$cast" '@checked constexpr long n = (long)(char *)8;'
refused "$cast" "$statics
@comptime Node *two(void) { return MakeIntLiteral(2); }
@checked struct { int n; int *p @single; } v = { two(), (int *)raw };"
refused "$literal" '@checked int *p @single = (int[2]){1, 2};'
accepted "$statics
@checked int *p @single = &num;
@checked int *q @single = NULL;
@checked int *r @single = (int *)0;
@checked char *t @ntarray @bounds(unknown) = \"hi\";
@checked struct s *v @single = &(struct s){ &num };
@checked void (*h)(void) = (void (*)(void))0;"
accepted "$statics
@checked void f(void) { @unchecked { static int *p = (int *)raw; } }
int *p = (int *)raw, *q = (int[2]){1, 2};"
# The definition is in the region, not what declared it first.
printf '#pragma once\nextern int *p @single;\n' >first.h
refused "$cast" "$statics
#include \"first.h\"
#pragma CHECKED_SCOPE on
int *p @single = (int *)raw;"
# Each is reported once: a repeated element, and one inside a literal.
for init in 'int * @single v _Checked[4] = { [0 ... 3] = (int *)raw };' \
            'struct s *v @single = &(struct s){ (int *)raw };'; do
    printf '%s\n%s\n@checked %s\nint main(void) { return 42; }\n' "$HEADER" \
        "$statics" "$init" >once.c
    "$CCCC" run --plugin-opt=checked-regions=warn once.c >out.txt 2>err.txt
    [ $? -eq 42 ] && [ "$(grep -c "$cast" err.txt)" -eq 1 ] ||
        { cat err.txt >&2; fail "not reported once: $init"; }
done

# Every spelling of a region.
refused "$pointer" '#pragma cccc checked begin
int *p;
#pragma cccc checked end'
refused "$pointer" '#pragma CHECKED_SCOPE on
int *p;'
refused "$pointer" '#pragma CHECKED_SCOPE ON
#pragma CHECKED_SCOPE push
#pragma CHECKED_SCOPE off
int *q;
#pragma CHECKED_SCOPE pop
int *p;'
refused "$pointer" 'void f(void) { _Checked { int *p; } }'
refused "$pointer" 'void f(int x) { if (x) _Checked { int *p; } }'
refused "$pointer" 'static _Checked void f(void) { int *p; }'
refused "$pointer" 'void f(void) _Checked { _Unchecked { _Checked { int *p; } } }'

refused "" '#pragma cccc checked begin
int x;'
refused "" '#pragma cccc checked end'

# A push and its pop are in one file.
open="never popped in its file"
none="nothing to pop: no 'checked' region was pushed in this file"
printf '#pragma once\n#pragma CHECKED_SCOPE push\n#pragma CHECKED_SCOPE on\n' >open.h
printf '#pragma once\n#pragma CHECKED_SCOPE pop\n' >pop.h
printf '#pragma once\n#pragma CHECKED_SCOPE push\n#pragma CHECKED_SCOPE pop\n' >both.h
refused "$open" '#pragma CHECKED_SCOPE push'
grep -q '^bad.c:3:' err.txt || fail "the error is not at the push"
refused "$open" '#pragma CHECKED_SCOPE push
#pragma CHECKED_SCOPE push
#pragma CHECKED_SCOPE pop'
refused "$open" 'void f(void) {
#pragma CHECKED_SCOPE push
}'
refused "$open" '#include "open.h"'
refused "$none" '#pragma CHECKED_SCOPE pop'
refused "$none" '#include "open.h"
#pragma CHECKED_SCOPE pop'
refused "$none" '#pragma CHECKED_SCOPE push
#include "pop.h"
#pragma CHECKED_SCOPE pop'
accepted '#pragma CHECKED_SCOPE push
#include "both.h"
#pragma CHECKED_SCOPE push
#pragma CHECKED_SCOPE pop
#pragma CHECKED_SCOPE pop'

# Unchecked code, and what a region does not reach.
accepted '_Checked void f(void) { _Unchecked { int *p; int a[3]; } }'
accepted '@checked void f(void) { @unchecked { int *p; } }'
accepted '_Unchecked void f(int *p) { }'
accepted '#pragma cccc checked begin
#include <stdio.h>
#pragma cccc unchecked begin
int *p;
#pragma cccc unchecked end
#pragma cccc checked end'
accepted '#pragma CHECKED_SCOPE on
#pragma CHECKED_SCOPE off
int *p;'
accepted '@checked void f(void (*g)(void)) { void (*h)(void) = g; }'
accepted 'int *raw(void) { return 0; }
@checked void f(void) { int *p @array @bounds(unknown) = raw(); }'

# A system header's casts are its own.
mkdir -p sys
printf '#pragma once\n#define FAILED ((char *)-1)\n' >sys/failed.h
printf '%s\n#include <failed.h>\n@checked int f(void) { return FAILED == 0; }\nint main(void) { return 42 + f(); }\n' "$HEADER" >s.c
"$CCCC" run -I sys s.c >out.txt 2>err.txt
[ $? -eq 42 ] || { cat err.txt >&2; fail "a system header's cast"; }
printf '#pragma once\n#define FAILED ((char *)-1)\n' >mine.h
refused "$cast" '#include "mine.h"
@checked int f(void) { return FAILED == 0; }'

# A region a header writes holds, however it is included.
printf '#pragma once\n#pragma CHECKED_SCOPE on\nstatic int *lib;\n' >own.h
for include in '<own.h>' '"own.h"'; do
    printf '%s\n#include %s\nint main(void) { return 42; }\n' "$HEADER" "$include" >h.c
    expect_fail "$CCCC" run -I . h.c
    grep -q "$pointer" err.txt || fail "a region in $include"
done

# A file that does not include the library cannot use its pragma.
printf '%s\nint main(void) { return 42; }\n' "$HEADER" >main.c
printf '#pragma CHECKED_SCOPE on\nint *g;\n' >util.c
expect_fail "$CCCC" run main.c util.c
grep -q "handlers, but not in this file" err.txt || fail "util.c ignores it"

# A region's rules hold with the run-time checks off, and can warn instead.
printf '%s\n@checked int *g;\nint main(void) { return 42; }\n' "$HEADER" >w.c
expect_fail "$CCCC" run --plugin-opt=checked=off w.c
"$CCCC" run --plugin-opt=checked-regions=warn w.c >out.txt 2>err.txt
[ $? -eq 42 ] && grep -q "warning: .*$pointer" err.txt ||
    fail "checked-regions=warn warns"
expect_fail "$CCCC" run -Werror --plugin-opt=checked-regions=warn w.c

# checked-calls reports calls that leave checked code.
cat >defs.c <<'EOF2'
int mine(int *p) { return 0; }
int sink(int *p, int n) { return 0; }
int *make(int n) { return 0; }
int bounded(int *p, int n) { return 0; }
EOF2
printf 'int mine(int *p);\n' >mine2.h
# calls COUNT PATTERN SOURCE: SOURCE runs with COUNT warnings.
calls() {
    printf '%s\n#include <string.h>\n#include "mine2.h"\n%s\n%s\nint main(void) { return 42; }\n' \
        "$HEADER" 'int sink(int *p, int n);
int *make(int n);
int bounded(int *p @array @count(n), int n);' "$3" >calls.c
    "$CCCC" run --plugin-opt=checked-calls=warn calls.c defs.c >out.txt 2>err.txt
    got=$?
    [ "$got" -eq 42 ] && [ "$(grep -c 'warning: ' err.txt)" -eq "$1" ] &&
        { [ "$1" -eq 0 ] || grep -q "$2" err.txt; } || {
        cat err.txt >&2
        fail "expected $1 of '$2' ($got): $3"
    }
}
f='@checked void f(int *a @array @count(n), int n)'
lost="passed to unchecked parameter 1 of"
calls 1 "$lost 'sink'" "$f { sink(a + 1, n); }"
calls 1 "$lost 'sink'" '@checked void f(void) { int v _Checked[4]; sink(v, 4); }'
calls 1 "$lost 'mine'" "$f { mine(a); }"
calls 1 "'sink', which takes an unchecked pointer" "$f { sink(0, 1); }"
calls 1 "'make', which returns an unchecked pointer" "$f { make(1); }"
calls 0 "" "$f { bounded(a, n); }"
calls 0 "" "$f { memset(a, 0, 4); __builtin_memset(a, 0, 4); strchr(\"a\", 'a'); }"
calls 0 "" "$f { int (*g)(int *, int) = sink; g(a, n); }"
calls 0 "" "$f { @unchecked { sink(a, n); } }"
calls 0 "" "$f { int *q @array @count(n) = assume_count(a, n); }"
calls 0 "" 'void f(int *a @array @count(n), int n) { sink(a, n); }'
calls 0 "" "@trusted int sink(int *p, int n);
$f { sink(a, n); }"
calls 0 "" "$f { sink(a, n); }
@trusted int sink(int *p, int n);"
refused "goes on a function" '@trusted int g;'
printf '%s\nint sink(int *p, int n);\n%s { sink(a, n); }\nint main(void) { return 42; }\n' "$HEADER" "$f" >calls.c
"$CCCC" run calls.c defs.c >out.txt 2>err.txt
[ $? -eq 42 ] && ! grep -q "warning" err.txt || fail "checked-calls is off by default"
expect_fail "$CCCC" run --plugin-opt=checked-calls=error calls.c defs.c
grep -q "error: .*$lost 'sink'" err.txt || fail "checked-calls=error"
expect_fail "$CCCC" run --plugin-opt=checked-calls=maybe calls.c defs.c
grep -q "checked-calls is warn or error, not 'maybe'" err.txt || fail "checked-calls=maybe"
# Only the static that is marked is trusted.
for file in one two; do
    [ $file = one ] && mark=@trusted || mark=
    printf '#include <cccc/checked.h>\n%s static int own(int *p) { return 0; }\n@checked void %s(int *a @single) { own(a); }\n' \
        "$mark" $file >$file.c
done
"$CCCC" run --plugin-opt=checked-calls=warn one.c two.c calls.c defs.c >out.txt 2>err.txt
grep -q "^two.c:3:" err.txt && ! grep -q "^one.c" err.txt || fail "a static's @trusted"

# A method is trusted in the ones above it.
cat >method.c <<'EOF2'
#include <cccc/checked.h>
#include <cccc/methods.h>
typedef struct P {
    int a;
    @checked int first(P *self @single, int *p @single) { return self->second(p); }
    @trusted int second(P *self, int *p) { return *p; }
} P;
int main(void) { return 42; }
EOF2
"$CCCC" run --plugin-opt=checked-calls=error method.c >out.txt 2>&1
[ $? -eq 42 ] || fail "a @trusted method: $(cat out.txt)"

# A region mark on a method covers its body.
cat >borrow.c <<'EOF2'
#include <cccc/borrow.h>
#include <cccc/methods.h>
typedef struct P {
    int a;
    MARK int bad(P *self) { int *q; { int k = 1; q = &k; } return *q; }
} P;
int main(void) { return 42; }
EOF2
sed 's/MARK/@borrowed/' borrow.c >borrowed.c
sed 's/MARK/@unsafe/' borrow.c >unsafe.c
expect_fail "$CCCC" run borrowed.c
grep -q "'q' points to 'k', whose scope has ended" err.txt || fail "a @borrowed method"
"$CCCC" run --plugin=borrow unsafe.c >out.txt 2>&1
[ $? -eq 42 ] || fail "an @unsafe method: $(cat out.txt)"

# --plugin=checked includes the library, so its spellings work there.
printf '#pragma CHECKED_SCOPE on\nint *g;\nint main(void) { return 42; }\n' >plug.c
expect_fail "$CCCC" run --plugin=checked plug.c
grep -q "$pointer" err.txt || fail "the pragma under --plugin=checked"

refused "write bounds(lo, hi) or bounds(unknown)" 'void f(int *p @array @bounds(p)) { }'
exit 0
