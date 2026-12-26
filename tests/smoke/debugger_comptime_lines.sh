# cccc debug: comptime code compiled before the program leaves no source lines.
. "$(dirname "$0")/lib.sh"

# session FILE LINE...: debugs FILE with the lines as input, leaving out.txt.
session() {
    file=$1
    shift
    printf '%s\n' "$@" >session
    "$CCCC" debug "$file" <session >out.txt 2>&1 || true
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
lacks() {
    if grep -qF -- "$1" out.txt; then
        cat out.txt >&2
        fail "unexpected '$1'"
    fi
}

# Long enough for its code to cover the program's addresses.
{
    printf '%s\n' '#include <cccc/reflection.h>' \
        '[[cccc::comptime]] Node *ct(void) {' '    int t = 0;'
    i=0
    while [ $i -lt 40 ]; do
        echo "    t += $i; if (t > 1000) t = 0;"
        i=$((i + 1))
    done
    printf '%s\n' '    return MakeIntLiteral(3);' '}' \
        'int helper(int x) {' '    int y = x * 2;' '    return y;' '}' \
        'int main(void) {' '    int s = ct();' '    s += helper(18);' \
        '    return s + 3;' '}'
} >long.c

session long.c 'break main' continue bt 'break helper' continue bt \
    'break 10' 'break 52'
has 'main (at entry) at long.c:51'
has 'helper (at entry) at long.c:47'
has 'Could not find code for line 10'
has 'Breakpoint #2 set'
lacks 'At long.c:3:'
lacks 'At long.c:4:'

# A condition compiles the comptime code again above the paused program.
session long.c 'break 53 if s == ct() + 36' continue bt 'break 10' 'break 47'
has 'main at long.c:53'
has 'Could not find code for line 10'
has 'Breakpoint #1 set'

cat >checked.c <<'C'
#include <cccc/checked.h>
int f(int *p @array @count(n), int n) {
    return p[0] + n;
}
int main(void) {
    int a[2] = {40, 1};
    return f(a, 2);
}
C
session checked.c 'break main' continue bt 'break f' continue bt
has 'main (at entry) at checked.c:6'
has 'f (at entry) at checked.c:3'
lacks 'pass.h'
exit 0
