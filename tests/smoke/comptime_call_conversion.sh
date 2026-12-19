# A conversion of a comptime call is checked once the call expands.
. "$(dirname "$0")/lib.sh"

cat >head.h <<'C'
#pragma cccc comptime include <cccc/reflection.h>
struct pair {
    int a, b;
};
constexpr struct pair one = {1, 2};
[[cccc::comptime]] Node *pair(void) { return Quote("one"); }
[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }
void take_int(int n);
void take_pair(struct pair p);
C

# reject <message> <code>
reject() {
    printf '#include "head.h"\n%s\nint main(void) { return 42; }\n' "$2" >t.c
    expect_fail "$CCCC" run t.c
    grep -qF "$1" err.txt || fail "$2: no '$1' in $(cat err.txt)"
}

init_int="incompatible types when initializing type 'int'"
reject "$init_int" 'void f(void) { int x = pair(); (void)x; }'
reject "$init_int" 'int g = pair();'
reject "$init_int" 'void f(void) { static int x = pair(); (void)x; }'
reject "incompatible types when assigning to type 'int'" \
    'void f(void) { int x; x = pair(); (void)x; }'
reject "incompatible types when initializing type 'struct pair'" \
    'void f(void) { struct pair p = two(); (void)p; }'
reject "incompatible types when initializing type 'struct pair'" \
    'void f(void) { struct pair a[1] = {two()}; (void)a; }'
reject "incompatible types when returning" 'int f(void) { return pair(); }'
reject "incompatible types when returning" \
    'struct pair f(void) { return two(); }'
reject "incompatible type for argument 1" 'void f(void) { take_int(pair()); }'
reject "incompatible type for argument 1" 'void f(void) { take_pair(two()); }'
reject "invalid cast to type 'int'" 'void f(void) { (void)(int)pair(); }'
