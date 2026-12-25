# <cccc/safec.h>: marks that are not checked warn once, a project's own copy of
# safe-c's header does not switch the marks off, and both libraries report.
. "$(dirname "$0")/lib.sh"

# One warning per mark, at the code that uses it.
cat >marks.c <<'E2'
#include <cccc/safec.h>
#define FIELD(name) int name _Guarded_by(lock)
int lock;
FIELD(a);
FIELD(b);
int c _Requires(lock);
int unnamed(const int *__ended_by(end), const int *end);
int *__ended_by(end) result(int *end);
int minus(const int *__terminated_by(-1) p);
int zero(const char *__terminated_by(0) p);
void *_Owned_by(fclose) file;
int main(void) { return 42; }
E2
expect_exit 42 "$CCCC" run marks.c
cat >want.txt <<'E2'
marks.c:4 '_Guarded_by' is not checked [-Wattributes]
marks.c:6 '_Requires' is not checked [-Wattributes]
marks.c:7 '__ended_by' is not checked [-Wattributes]
marks.c:9 '__terminated_by' is not checked [-Wattributes]
marks.c:11 the function in '_Owned_by' is not checked [-Wattributes]
E2
awk '/^[^ ].*:[0-9]+: / { split($1, at, ":"); n = split(at[1], dir, "/")
                          place = dir[n] ":" at[2] }
     / \^ warning: / { sub(/.* \^ warning: /, ""); print place, $0 }' \
    err.txt >got.txt
diff want.txt got.txt >&2 || { cat err.txt >&2; fail "unchecked marks"; }

expect_exit 42 "$CCCC" run --plugin-opt=safec=quiet marks.c
[ -s err.txt ] && { cat err.txt >&2; fail "safec=quiet still reports"; }
expect_fail "$CCCC" run --plugin-opt=safec=loud marks.c
grep -q "safec is warn or quiet, not 'loud'" err.txt || fail "option value"

# A copy of safe-c's header defines the marks as nothing.
cat >copy.h <<'E2'
#ifndef __SAFEC_H
#define __SAFEC_H
#define __counted_by(n)
#define _Owned
#define _Take(place) (place)
#endif
E2
cat >body.h <<'E2'
int at(const int *__counted_by(n) p, int n) { return p[n]; }
int main(void) {
    int a[1] = {0};
    return at(a, 1);
}
E2
printf '#include "copy.h"\n#include <cccc/safec.h>\n#include "body.h"\n' >before.c
printf '#include <cccc/safec.h>\n#include "copy.h"\n#include "body.h"\n' >after.c
printf '#include <cccc/checked.h>\n#include <cccc/borrow.h>\n#include <cccc/safec.h>\n#include "body.h"\n' >order1.c
printf '#include <cccc/safec.h>\n#include <cccc/borrow.h>\n#include <cccc/checked.h>\n#include "body.h"\n' >order2.c
for f in before after order1 order2; do
    expect_exit 255 "$CCCC" run $f.c
    grep -q 'CHECKED BOUNDS VIOLATION' err.txt out.txt || fail "$f: not checked"
done
expect_exit 255 "$CCCC" run --plugin=safec body.h

# The borrow checker follows the marks and `_Take`.
cat >owns.c <<'E2'
#include <cccc/safec.h>
#include <stdlib.h>
struct item { char *_Owned _Nullable name; };
void moved(struct item *it) {
    char *s = _Take(it->name);
    free(s);
    free(s);
}
void lost(void) {
    char *p = malloc(4);
    char *s = _Take(p);
}
void fine(struct item *it) {
    char *s = _Take(it->name);
    free(s);
    free(it->name);
}
char twice(char **list, int i) { return *_Take(list[i++]); }
E2
expect_fail "$CCCC" --emit=lowered -o /dev/null owns.c
grep -q "'_Take' reads its operand twice" err.txt || fail "_Take operand"
sed '/^char twice/d' owns.c >owns2.c
expect_fail "$CCCC" --emit=lowered -o /dev/null owns2.c
grep -q "'s' is freed twice" err.txt || { cat err.txt >&2; fail "_Take moved"; }
grep -q "'s' is not freed before its scope ends" err.txt &&
    grep -q "2 errors generated" err.txt || { cat err.txt >&2; fail "_Take reports"; }
