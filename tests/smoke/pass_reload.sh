# After a reload or `fix`, a comptime pass looks names up as it did in the
# build: in its own file, then in the file of the function it rewrites.
. "$(dirname "$0")/lib.sh"

# The pass makes each function named *_hooked return hook(), from its own file.
pass_file() {
    cat <<END
#include <cccc/reflection.h>
#include <string.h>
static int hook(void) { return $1; }
[[cccc::comptime]] void hooked(Obj *fn) {
    int n = strlen(ObjName(fn));
    if (n > 7 && !strcmp(ObjName(fn) + n - 7, "_hooked"))
        ReplaceNode(FnBody(fn), Quote("{ return hook(); }"));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(hooked));
}
install();
END
}

# program DIR ORDER: a pass file and a file with a `hook` of its own.
pass_file 30 >pass.c
cat >use.c <<'END'
static int hook(void) { return 1000; }
int a_hooked(void) { return 1; }
int use_value(void) { return a_hooked(); }
END
# main swaps in NAME.new for NAME.c, stops for the debugger, then calls what was
# reloaded.
cat >main.c <<'END'
#include <stdlib.h>
int use_value(void);
static int hook(void) { return 500; }
static void stop(void) {}
int main(void) {
    system("for f in *.new; do test -f \"$f\" && cp \"$f\" \"${f%.new}.c\"; done; true");
    stop();
    return use_value() + hook() - hook();
}
END

# session FILES COMMANDS CODE NAME
session() {
    printf '%s\n' "break stop" "continue" "$2" "continue" "quit" |
        "$CCCC" debug $1 >out.txt 2>&1
    got=$?
    [ $got -eq $3 ] || { cat out.txt >&2; fail "$4: exit $got, expected $3"; }
}

# The same names, whichever file is listed first and whichever is reloaded.
for files in "pass.c use.c main.c" "use.c pass.c main.c"; do
    cp use.c use.orig
    sed 's/return 1; }/return 2; }/' use.orig >use.new
    session "$files" "reload use.c" 30 "$files: reload of the rewritten file"
    grep -q "reloaded use.c: 1 changed" out.txt ||
        { cat out.txt >&2; fail "$files: use.c was not reloaded"; }
    cp use.orig use.c
    rm use.new
done

# A reload of the pass's file: its new hook, and a `static` it adds.
cp pass.c pass.orig
pass_file 31 >pass.new
cp use.c use.orig
sed 's/return 1; }/return 2; }/' use.orig >use.new
session "pass.c use.c main.c" "reload pass.c
reload use.c" 31 "reload of the pass file"
cp pass.orig pass.c
cp use.orig use.c
rm pass.new use.new

cp use.c use.orig
cat >use.new <<'END'
static int hook(void) { return 1000; }
static int added(void) { return 4; }
[[cccc::comptime]] void adds(Obj *fn) {
    if (!strcmp(ObjName(fn), "a_hooked"))
        ReplaceNode(FnBody(fn), Quote("{ return added() + 40; }"));
}
[[cccc::comptime]] void install_adds(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(adds));
}
install_adds();
int a_hooked(void) { return 2; }
int use_value(void) { return a_hooked(); }
END
sed -i.bak '1i\
#include <cccc/reflection.h>\
#include <string.h>
' use.new
session "pass.c use.c main.c" "reload use.c" 44 "a reload adding a static its own pass uses"
cp use.orig use.c
rm use.new

# A failing pass refuses the reload, and leaves the lookup usable.
cat >deny.c <<'END'
#include <cccc/reflection.h>
#include <string.h>
[[cccc::comptime]] void deny(Obj *fn) {
    if (!strcmp(ObjName(fn), "denied"))
        MacroErrorAt(0, "denied");
}
[[cccc::comptime]] void install_deny(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(deny));
}
install_deny();
END
cat >d.c <<'END'
int value_hooked(void) { return 1; }
END
cp d.c d.orig
{ cat d.orig; echo 'int denied(void) { return 0; }'; } >d.new
sed -i.bak 's/return 1;/return 2;/' d.new
cat >e.c <<'END'
#include <stdlib.h>
int value_hooked(void);
static void stop(void) {}
int main(void) {
    system("cp d.new d.c");
    stop();
    return value_hooked();
}
END
session "pass.c deny.c d.c e.c" "reload d.c" 30 "a refused reload"
grep -q "denied" out.txt || { cat out.txt >&2; fail "no pass error"; }
grep -q "reloaded d.c" out.txt && { cat out.txt >&2; fail "a failed pass was accepted"; }

cp d.orig d.c

# The lookup is whole again after it: `fix` on the last file rewrites a function.
sed 's/return value_hooked();/int more_hooked(void); return value_hooked() + more_hooked() - 1;/' e.c >e.tmp
mv e.tmp e.c
cat >>e.c <<'END'
int more_hooked(void) { return 1; }
END
session "pass.c deny.c d.c e.c" "reload d.c
fix more_hooked
int more_hooked(void) { return 2; }" 59 "fix after a refused reload"
grep -q "more_hooked replaced" out.txt || { cat out.txt >&2; fail "fix did not run"; }
cp d.orig d.c

# `fix` reaches the last file only.
session "pass.c use.c main.c" "fix a_hooked
int a_hooked(void) { return 9; }" \
    30 "fix of an earlier file's function"
grep -q "not a function defined in this file" out.txt ||
    { cat out.txt >&2; fail "fix of an earlier file was accepted"; }

# A `static` the reload adds, which only the pass quotes, for a new function.
cat >qp.c <<'END'
#include <cccc/reflection.h>
#include <string.h>
[[cccc::comptime]] void quotes(Obj *fn) {
    if (!strcmp(ObjName(fn), "b_new"))
        ReplaceNode(FnBody(fn), Quote("{ return later(); }"));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(quotes));
}
install();
END
cp use.orig use.c
sed 's/return a_hooked(); }/int b_new(void); return b_new(); }/' use.orig >use.new
cat >>use.new <<'END'
static int later(void) { return 34; }
int b_new(void) { return 2; }
END
session "qp.c use.c main.c" "reload use.c" 34 "a static only the reloaded file has"
cp use.orig use.c
rm use.new

# A pass that stops with an error inside a chained lookup leaves it whole.
cat >bad.c <<'END'
#include <cccc/reflection.h>
#include <string.h>
[[cccc::comptime]] void bad(Obj *fn) {
    if (!strcmp(ObjName(fn), "bad_name"))
        ReplaceNode(FnBody(fn), Quote("{ return nothing_here(); }"));
}
[[cccc::comptime]] void install_bad(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(bad));
}
install_bad();
END
echo 'int c_hooked(void) { return 1; }' >t.c
printf 'int c_hooked(void) { return 2; }\nint bad_name(void) { return 0; }\n' >t.bad
echo 'int c_hooked(void) { return 3; }' >t.good
cat >m2.c <<'END'
#include <stdlib.h>
int c_hooked(void);
static void stop(void) {}
int main(void) {
    system("cp t.bad t.c");
    stop();
    system("cp t.good t.c");
    stop();
    return c_hooked();
}
END
session "pass.c bad.c t.c m2.c" "reload t.c
continue
reload t.c" 30 "a good reload after a pass stopped"
grep -q "nothing_here" out.txt || { cat out.txt >&2; fail "no error from the pass"; }

# A header's functions are rewritten with the lookup of the file including it.
echo 'int h_hooked(void) { return 1; }' >h.h
sed 's/return 1; }/return 2; }/' h.h >h.new
cat >inc.c <<'END'
#include "h.h"
#include <stdlib.h>
static void stop(void) {}
int main(void) {
    system("cp h.new h.h");
    stop();
    return h_hooked();
}
END
session "pass.c inc.c" "reload h.h" 30 "reload of a header"
grep -q "reloaded inc.c: 1 changed" out.txt ||
    { cat out.txt >&2; fail "the header was not reloaded"; }

# Nor one the last file only declares.
printf 'int val(void) { return 1; }\n' >a.c
printf 'int val(void);\nstatic void stop(void) {}\nint main(void) { stop(); return val(); }\n' >v.c
session "a.c v.c" "fix val
int val(void) { return 9; }" 1 "fix of a function the last file declares"
grep -q "not a function defined in this file" out.txt ||
    { cat out.txt >&2; fail "fix of a declared function was accepted"; }

# What a reload changes or adds in the pass's file is what a later `fix` gets.
cat >l.c <<'END'
#include <stdlib.h>
static void stop(void) {}
static int hook(void) { return 500; }
int c_hooked(void) { return 1; }
int main(void) {
    system("cp pass.new pass.c");
    stop();
    return c_hooked();
}
END
sed 's/return 30; }/return 31; }/' pass.orig >pass.new
session "pass.c l.c" "reload pass.c
fix c_hooked
int c_hooked(void) { return 2; }" 31 "fix after a reload changed the pass's static"
cp pass.orig pass.c
sed 's/return hook(); }/return extra(); }/; s/^static int hook.*/&\
static int extra(void) { return 32; }/' pass.orig >pass.new
session "pass.c l.c" "reload pass.c
fix c_hooked
int c_hooked(void) { return 2; }" 32 "fix after a reload added a static to the pass"
cp pass.orig pass.c
rm pass.new

# What a reload adds to a file stays visible to a later `fix`.
sed 's/return hook(); }/return (Num)abs(-EXTRA); }/; s/^static int hook.*/&\
typedef int Num;\
enum { EXTRA = 33 };\
int abs(int);/' pass.orig >pass.new
session "pass.c l.c" "reload pass.c
fix c_hooked
int c_hooked(void) { return 2; }" 33 "fix after a reload added a typedef"
cp pass.orig pass.c
rm pass.new

# A reload's new value of a name is the one a later `fix` sees.
sed 's/return hook(); }/return EXTRA + (int)sizeof(Num) + (int)sizeof(struct S); }/; s/^static int hook.*/&\
enum { EXTRA = 1 };\
typedef char Num;\
struct S { char a; };/' pass.orig >qv.c
sed 's/EXTRA = 1/EXTRA = 20/; s/typedef char Num/typedef int Num/; s/char a;/char a[9];/' qv.c >qv.new
sed 's/pass\.new pass\.c/qv.new qv.c/' l.c >lv.c
session "qv.c lv.c" "reload qv.c
fix c_hooked
int c_hooked(void) { return 2; }" 33 "fix after a reload changed a name"
rm qv.new

# A name a pass declares in a refused reload or `fix` does not outlive it, so
# it cannot hide the target file's own.
cat >mk.c <<'END'
#include <cccc/reflection.h>
#include <string.h>
// A block `static` has a generated name, so it is told by its value.
[[cccc::comptime]] void statics(Obj *var) {
    long tag = 0;
    VarInitInt(var, 0, 4, &tag);
    if (tag == 101) {
        Obj *made = MakeFunction("made", GetType("int"));
        WithFn(made) { FnSetBody(made, MakeReturn(MakeIntLiteral(5))); }
        PublishNode(made);
    }
    if (tag == 102)
        MacroErrorAt(0, "refused");
}
[[cccc::comptime]] void uses(Obj *fn) {
    if (!strcmp(ObjName(fn), "user_hooked"))
        ReplaceNode(FnBody(fn), Quote("{ return made() + 10 * (int)sizeof(made()); }"));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_VARIABLE, __cccc_reflect(statics));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(uses));
}
install();
END
maker='int maker(void) { static int r = 102; static int m = 101; return m + r; }'
# The file gains its own `made` only afterwards: MakeFunction needs a free name.
echo 'int user(void) { return 1; }' >n.c
cat >n.good <<'END'
static char made(void) { return 7; }
int user_hooked(void) { return 2; }
int user(void) { int user_hooked(void); return user_hooked(); }
END
cp n.c n.orig
echo 'int other(void) { return 0; }' >o.c
{ cat o.c; echo "$maker"; } >o.new
cat >nm.c <<'END'
#include <stdlib.h>
int user(void);
static void stop(void) {}
int main(void) {
    system("cp o.new o.c");
    stop();
    system("cp n.good n.c");
    stop();
    return user();
}
END
session "mk.c n.c o.c nm.c" "reload o.c
continue
reload n.c" 17 "a good reload after a refused one declared a name"
grep -q "refused" out.txt || { cat out.txt >&2; fail "no refusal"; }

cp n.orig n.c
cat >nf.c <<'END'
#include <stdlib.h>
int user(void);
static void stop(void) {}
int other(void) { return 0; }
int main(void) {
    system("cp n.good n.c");
    stop();
    return user() + other();
}
END
session "mk.c n.c nf.c" "fix other
int other(void) { static int r = 102; static int m = 101; return m + r; }
reload n.c" 17 "a good reload after a refused fix declared a name"
grep -q "refused" out.txt || { cat out.txt >&2; fail "no refusal"; }

# --watch applies the same lookup. It waits for another save after the program
# ends, so it is stopped once the result is out.
cp use.orig use.c
sed 's/return 1; }/return 2; }/' use.orig >use.new
cat >w.c <<'END'
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int use_value(void);
int main(void) {
    int before = use_value();
    system("sleep 1; cp use.new use.c");
    for (int i = 0; i < 20; i++)
        usleep(100000);
    printf("values %d %d\n", before, use_value());
    fflush(stdout);
    return 0;
}
END
"$CCCC" run --watch pass.c use.c w.c </dev/null >out.txt 2>&1 &
watcher=$!
i=0
while [ $i -lt 100 ] && ! grep -q values out.txt; do
    sleep 0.2
    i=$((i + 1))
done
kill $watcher 2>/dev/null
wait $watcher 2>/dev/null
grep -q "reloaded use.c: 1 changed" out.txt || { cat out.txt >&2; fail "--watch did not reload"; }
grep -q "values 30 30" out.txt || { cat out.txt >&2; fail "--watch lost the lookup"; }
cp use.orig use.c
rm use.new

# A check another file's header installed survives `fix`.
cat >lib.c <<'END'
#include <cccc/checked.h>
END
cat >m.c <<'END'
#include <string.h>
static char buf[4];
static int poke(int n) { return n; }
static void stop(void) {}
int main(void) { stop(); return poke(2) + 40; }
END
session "lib.c m.c" \
    "fix poke
static int poke(int n) { memset(buf, 0, 99); return n; }" \
    255 "a libc check after fix"
grep -qi "checked" out.txt || { cat out.txt >&2; fail "no checked report after fix"; }
