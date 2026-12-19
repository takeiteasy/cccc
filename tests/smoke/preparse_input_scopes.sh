# Each input's file-scope generator calls declare their names in a scope of
# their own: another input does not see them, and the linker treats what they
# generate like the inputs' own definitions.
. "$(dirname "$0")/lib.sh"

# A type a call makes is not visible in another input.
cat >g.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_g(void) { MakeTypedef("MyInt", GetType("int")); }
gen_g();
int from_h(void);
int main(void) { MyInt x = 40; return x + from_h(); }
EOS
cat >h.c <<'EOS'
int from_h(void) { return 2; }
EOS
expect_exit 42 "$CCCC" run g.c h.c
cat >h_bad.c <<'EOS'
int from_h(void) { MyInt y = 2; return y; }
EOS
expect_fail "$CCCC" run g.c h_bad.c
grep -q "MyInt" err.txt || fail "MyInt not reported: $(cat err.txt)"

# A generated function is declared in the input whose call made it only.
cat >k.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_k(void) {
    Obj *fn = MakeFunction("made_in_k", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(40)));
}
gen_k();
int from_l(void);
int main(void) { return made_in_k() + from_l() - 40; }
EOS
cat >l.c <<'EOS'
int from_l(void) { return made_in_k() + 2; }
EOS
expect_fail "$CCCC" run k.c l.c
grep -q "call to undeclared function 'made_in_k'" err.txt ||
    fail "no undeclared-function error: $(cat err.txt)"
cat >l_proto.c <<'EOS'
int made_in_k(void);
int from_l(void) { return made_in_k() + 2; }
EOS
expect_exit 42 "$CCCC" run k.c l_proto.c

# A generated signature naming the generator's own typedef is not prepended to
# an input that cannot spell it.
cat >m.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_m(void) {
    Type *t = MakeTypedef("MyLong", GetType("long"));
    Obj *fn = MakeFunction("make_m", t);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(40)));
}
gen_m();
int from_n(void);
int main(void) { MyLong v = make_m(); return (int)v + from_n(); }
EOS
cat >n.c <<'EOS'
int from_n(void) { return 2; }
EOS
expect_exit 42 "$CCCC" run m.c n.c

# Both inputs generate `helper`.
for x in p q; do
    {
        echo '#pragma cccc comptime include <cccc/reflection.h>'
        echo "[[cccc::comptime]] void gen_$x(void) {"
        echo '    Obj *fn = MakeFunction("helper", GetType("int"));'
        [ $x = p ] && echo '    FnSetBody(fn, MakeReturn(MakeIntLiteral(40)));'
        [ $x = q ] && echo '    FnSetBody(fn, MakeReturn(MakeIntLiteral(2)));'
        echo '}'
        echo "gen_$x();"
        [ $x = p ] && echo 'int from_q(void); int main(void) { return helper() + from_q(); }'
        [ $x = q ] && echo 'int from_q(void) { return helper(); }'
        echo "int helper(void);"
    } >dup_$x.c
done
expect_fail "$CCCC" run dup_p.c dup_q.c
grep -q "redefinition of 'helper'" err.txt ||
    fail "no duplicate-name error: $(cat err.txt)"

# Two external globals of one name are a link error as well.
for x in p q; do
    cat >dupg_$x.c <<EOS
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_$x(void) { GlobalVar("counter", GetType("int")); }
gen_$x();
EOS
done
echo 'int main(void) { return 0; }' >>dupg_p.c
expect_fail "$CCCC" run dupg_p.c dupg_q.c
grep -q "redefinition of 'counter'" err.txt ||
    fail "no duplicate-global error: $(cat err.txt)"

# One input cannot generate a name twice.
cat >twice.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen1(void) { MakeFunction("dup", GetType("int")); }
[[cccc::comptime]] void gen2(void) { MakeFunction("dup", GetType("int")); }
gen1();
gen2();
int main(void) { return 0; }
EOS
expect_fail "$CCCC" run twice.c
grep -q "expected unique generated function name" err.txt ||
    fail "no same-input duplicate error: $(cat err.txt)"
cat >twiceg.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen1(void) { GlobalVar("g", GetType("int")); }
[[cccc::comptime]] void gen2(void) { GlobalVar("g", GetType("int")); }
gen1();
gen2();
int main(void) { return 0; }
EOS
expect_fail "$CCCC" run twiceg.c
grep -q "expected unique generated global name" err.txt ||
    fail "no same-input duplicate global error: $(cat err.txt)"

# A generated static is private to the input whose call made it.
cat >s_one.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    FnSetStatic(fn, true);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
}
gen();
int main(void) { return helper(); }
EOS
expect_exit 42 "$CCCC" run s_one.c
for x in p q; do
    v=40
    [ $x = q ] && v=2
    cat >st_$x.c <<EOS
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_$x(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    FnSetStatic(fn, true);
    FnSetBody(fn, MakeReturn(MakeIntLiteral($v)));
    Obj *v = GlobalVar("counter", GetType("int"));
    GlobalVarSetStatic(v, true);
}
gen_$x();
EOS
done
echo 'int from_q(void); int main(void) { counter = 40; return helper() + from_q() + counter; }' >>st_p.c
echo 'int from_q(void) { counter = 2; return counter - 2; }' >>st_q.c
expect_exit 80 "$CCCC" run st_p.c st_q.c
expect_exit 0 "$CCCC" -o st_out st_p.c st_q.c
expect_exit 80 ./st_out

# An external generated function and a static one of the same name.
cat >mx_p.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_p(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(40)));
}
gen_p();
int from_q(void);
int main(void) { return helper() + from_q(); }
EOS
cat >mx_q.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_q(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    FnSetStatic(fn, true);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(2)));
}
gen_q();
int from_q(void) { return helper(); }
EOS
expect_exit 42 "$CCCC" run mx_p.c mx_q.c
expect_exit 0 "$CCCC" -o mx_out mx_p.c mx_q.c
expect_exit 42 ./mx_out
expect_exit 0 "$CCCC" -o mx_out2 mx_q.c mx_p.c
expect_exit 42 ./mx_out2

# Both inputs include one header that declares a function and each call builds
# a call to it.
cat >fn_h.h <<'EOS'
int twice(int);
EOS
cat >fn_a.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#include "fn_h.h"
[[cccc::comptime]] void gen_fa(void) {
    Obj *fn = MakeFunction("fa", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeFuncCall(MakeVarRef("twice"), (Node *[]){MakeIntLiteral(20)}, 1)));
}
gen_fa();
int fb(void);
int twice(int x) { return x + x; }
int main(void) { return fa() + fb() + 2 - 40; }
EOS
cat >fn_b.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#include "fn_h.h"
[[cccc::comptime]] void gen_fb(void) {
    Obj *fn = MakeFunction("fb", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeFuncCall(MakeVarRef("twice"), (Node *[]){MakeIntLiteral(20)}, 1)));
}
gen_fb();
int fa(void);
EOS
expect_exit 42 "$CCCC" run fn_a.c fn_b.c
expect_exit 0 "$CCCC" -o fn_out fn_a.c fn_b.c
expect_exit 42 ./fn_out

# Expansion lists every input's globals once, a generated one among them, and a
# global one input's call names is the one another defines.
cat >ls_p.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
int shared = 40;
[[cccc::comptime]] void gen_p(void) {
    Obj *fn = MakeFunction("one", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeVarRef("shared")));
}
gen_p();
int two(void);
[[cccc::comptime]] static int listed(const char *name) {
    int times = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (strcmp(ObjName(GlobalAt(i)), name) == 0)
            times++;
    return times;
}
[[cccc::comptime]] Node *once(void) {
    return MakeIntLiteral(listed("shared") == 1 && listed("one") == 1 &&
                          listed("two") == 1 && listed("main") == 1);
}
int main(void) { return once() ? one() + two() - 40 : 1; }
EOS
cat >ls_q.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
extern int shared;
[[cccc::comptime]] void gen_q(void) {
    Obj *fn = MakeFunction("two", GetType("int"));
    FnSetBody(fn, Quote("return shared + 2;"));
}
gen_q();
EOS
expect_exit 42 "$CCCC" run ls_p.c ls_q.c
expect_exit 0 "$CCCC" -o ls_out ls_p.c ls_q.c
expect_exit 42 ./ls_out

# A call binds to its own input's static, and cannot name another's.
cat >sg_p.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
static int s = 1;
static int only_p = 5;
[[cccc::comptime]] void gen_p(void) {
    Obj *fn = MakeFunction("get_p", GetType("int"));
    FnSetBody(fn, Quote("return s;"));
}
gen_p();
int get_q(void);
int main(void) { s = 40; return get_p() + get_q(); }
EOS
cat >sg_q.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
static int s = 2;
[[cccc::comptime]] void gen_q(void) {
    Obj *fn = MakeFunction("get_q", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeVarRef("s")));
}
gen_q();
EOS
expect_exit 42 "$CCCC" run sg_p.c sg_q.c
expect_exit 0 "$CCCC" -o sg_out sg_p.c sg_q.c
expect_exit 42 ./sg_out
cat >sg_bad.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen_q(void) {
    Obj *fn = MakeFunction("get_q", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeVarRef("only_p")));
}
gen_q();
EOS
expect_fail "$CCCC" run sg_p.c sg_bad.c
grep -q "'only_p' is static or constexpr in another input" err.txt ||
    fail "no other-input static error: $(cat err.txt)"

# Each input binds its own copy of a header's static.
echo 'static int h = 3;' >sh.h
cat >sh_p.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#include "sh.h"
[[cccc::comptime]] void gen_p(void) {
    Obj *fn = MakeFunction("get_p", GetType("int"));
    FnSetBody(fn, Quote("return h;"));
}
gen_p();
int other(void);
int main(void) { h = 4; if (other() != 1) return 1; return get_p() == 4 ? 42 : 2; }
EOS
cat >sh_q.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
#include "sh.h"
[[cccc::comptime]] void gen_q(void) {
    Obj *fn = MakeFunction("get_q", GetType("int"));
    FnSetBody(fn, Quote("return h;"));
}
gen_q();
int other(void) { h = 1; return get_q(); }
EOS
expect_exit 42 "$CCCC" run sh_p.c sh_q.c
