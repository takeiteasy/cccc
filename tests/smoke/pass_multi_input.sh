# A pass's names are looked up in the file that registered it, then in the file
# of what it rewrites, whatever order the files are given in.
. "$(dirname "$0")/lib.sh"

cat >pass.c <<'EOF2'
#include <cccc/reflection.h>
struct pair { int a, b; };
static int helper(int x) { return x + 1; }
int shared(int x) { return x; }

// `work` calls the pass's own helper; `hooked` calls what its file supplies.
@comptime Node *rewrite(Obj *fn) {
    if (!strcmp(ObjName(fn), "work"))
        return Quote("{ struct pair t = {0, shared(helper(41))}; return t.b; }");
    if (!strcmp(ObjName(fn), "hooked"))
        return Quote("{ app_type n = app_hook(); return n; }");
    return 0;
}
@comptime void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(rewrite));
}
install();
EOF2
cat >app.c <<'EOF2'
typedef long app_type;
static int helper(int x) { return x + 100; }
static app_type app_hook(void) { return helper(-58); }
int work(void) { return 0; }
int hooked(void) { return 0; }
int main(void) { return work() == 42 && hooked() == 42 ? 42 : 1; }
EOF2

CC=$(real_cc)
for order in "pass.c app.c" "app.c pass.c"; do
    expect_exit 42 "$CCCC" run $order
    expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" $order -o app
    expect_exit 42 ./app
done
expect_exit 42 "$CCCC" run --plugin=pass.c app.c

# Variable and unit passes look up in their own file too.
cat >kinds.c <<'EOF2'
#include <cccc/reflection.h>
struct limit { int most; };
static int limit_of(void) { return (int)sizeof(struct limit); }

@comptime void vars(Obj *var) {
    if (strcmp(ObjName(var), "over"))
        return;
    // The pass's own `struct limit`, and a type only the variable's file has.
    if (TypeSize(GetType("struct limit")) != 4)
        MacroErrorAt(0, "another file's struct limit");
    if (TypeSize(GetType("use_only")) != 2)
        MacroErrorAt(0, "no use_only");
}
@comptime void unit(void) {
    Obj *fn = MakeFunction("made", GetType("int"));
    WithFn(fn) { FnSetBody(fn, Quote("return limit_of() == 4;")); }
}
@comptime void install_kinds(void) {
    RegisterPass(PASS_VARIABLE, __cccc_reflect(vars));
    RegisterPass(PASS_UNIT, __cccc_reflect(unit));
}
install_kinds();
EOF2
cat >use.c <<'EOF2'
struct limit { char c[64]; };
typedef short use_only;
static int limit_of(void) { return 0; }
int over = 1;
int made(void);
int main(void) { return made() && over && !limit_of() ? 42 : 1; }
EOF2
for order in "kinds.c use.c" "use.c kinds.c"; do
    expect_exit 42 "$CCCC" run $order
    expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" $order -o kinds
    expect_exit 42 ./kinds
done

# A name neither file has is an error.
cat >none.c <<'EOF2'
int hooked(void) { return 0; }
int main(void) { return hooked(); }
EOF2
expect_fail "$CCCC" run pass.c none.c
