# A comptime builder given a NULL required argument, or input of the wrong
# kind, reports it at the call instead of building a wrong tree.
. "$(dirname "$0")/lib.sh"

# bad BODY MESSAGE: BODY runs inside WithFn(fn) of an int function f(int p);
# compiling must fail with MESSAGE.
n=0
bad() {
    n=$((n + 1))
    cat >"bad$n.c" <<EOF2
#pragma cccc comptime include <cccc/reflection.h>
typedef struct { int x; int bits : 3; } P;
static P gp;
static P mk(void) { return gp; }
typedef enum { A, B } E;
typedef int I16 __attribute__((aligned(16)));
typedef int Fn(void);
struct Inc;
[[cccc::comptime]] int cv = 1;
[[cccc::comptime]] struct { int w; } cs = { 2 };
[[cccc::comptime]] Node *rv(void) { return MakeIntLiteral(1); }
[[cccc::comptime]] void gen(void) {
    Obj *fn = MakeFunction("f", GetType("int"));
    FnAddParam(fn, "p", GetType("int"));
    Type *it = GetType("int");
    Node *one = MakeIntLiteral(1);
    Node *none = NULL;
    (void)it; (void)one; (void)none;
    WithFn(fn) { $1 }
}
gen();
int main(void) { return 0; }
EOF2
    expect_fail "$CCCC" run "bad$n.c"
    grep -qF -- "$2" err.txt || {
        cat err.txt >&2
        fail "bad$n.c ($1): expected '$2'"
    }
}

bad 'MakePointer(NULL);' 'MakePointer: base type is NULL'
bad 'MakeArray(NULL, 1);' 'MakeArray: element type is NULL'
bad 'MakeArray(it, -1);' 'MakeArray: length is negative'
multiple='size of array element is not a multiple of its alignment'
bad 'MakeArray(GetType("I16"), 2);' "MakeArray: $multiple"
bad 'InitArray(GetType("I16"), one, one);' "InitArray: $multiple"
bad 'MakeArray(GetType("void"), 2);' 'MakeArray: array has incomplete element type'
bad 'MakeArray(GetType("struct Inc"), 2);' 'MakeArray: array has incomplete element type'
bad 'MakeArray(GetType("Fn"), 2);' 'MakeArray: array of functions'
bad 'MakeArray(GetType("long"), 2000000000);' 'MakeArray: array is larger than 2 GiB'
bad 'MakeConst(NULL);' 'MakeConst: type is NULL'
bad 'TypeMethodSoFar(GetType("P"), NULL);' 'TypeMethodSoFar: no name'
bad 'TypeStaticMethod(GetType("P"), NULL);' 'TypeStaticMethod: no name'
bad 'MakeMarked(NULL, "noescape");' 'MakeMarked: type is NULL'
bad 'MakeMarked(GetType("int"), NULL);' 'MakeMarked: name is NULL'
bad 'MakeVolatile(NULL);' 'MakeVolatile: type is NULL'
bad 'MakeStringLiteral(NULL);' 'MakeStringLiteral: string is NULL'
bad 'MakeParamRef(fn, "nope");' "MakeParamRef: 'f' has no parameter 'nope'"
bad 'MakeBinary(NK_ADD, none, one);' 'MakeBinary: left operand is NULL'
bad 'MakeBinary(NK_ADD, one, none);' 'MakeBinary: right operand is NULL'
bad 'MakeUnary(NK_NEG, none);' 'MakeUnary: operand is NULL'
bad 'MakeCast(none, it);' 'MakeCast: expression is NULL'
bad 'MakeCast(one, NULL);' 'MakeCast: type is NULL'
bad 'MakeIf(none, one, NULL);' 'MakeIf: condition is NULL'
bad 'MakeSwitch(none);' 'MakeSwitch: condition is NULL'
bad 'MakeLocalVar("v", NULL);' 'MakeLocalVar: type is NULL'
bad 'MakeLocalVarUnique(NULL);' 'MakeLocalVarUnique: type is NULL'
bad 'MakeAssign(none, one);' 'MakeAssign: target is NULL'
rvalue='cannot take the address of an rvalue'
bad 'MakeUnary(NK_ADDR, Quote("mk()"));' "MakeUnary: $rvalue"
bad 'MakeUnary(NK_ADDR, MakeMember(Quote("mk()"), "x"));' "MakeUnary: $rvalue"
bad 'MakeUnary(NK_ADDR, Quote("({ gp; })"));' "MakeUnary: $rvalue"
bad 'MakeUnary(NK_ADDR, one);' "MakeUnary: $rvalue"
bad 'MakeUnary(NK_ADDR, Quote("gp.bits"));' 'MakeUnary: cannot take address of bitfield'
bad 'FnSetBody(fn, MakeReturn(MakeUnary(NK_ADDR, Quote("rv()"))));' "$rvalue"
bad 'FnSetBody(fn, MakeReturn(MakeUnary(NK_ADDR, Quote("(1, rv())"))));' "$rvalue"
bad 'MakeAssign(Quote("mk()"), one);' 'MakeAssign: expression is not assignable'
bad 'FnSetBody(fn, MakeReturn(MakeAssign(Quote("rv()"), one)));' 'expression is not assignable'
bad 'MakeAssign(one, none);' 'MakeAssign: value is NULL'
bad 'MakeMember(none, "x");' 'MakeMember: object is NULL'
bad 'MakeMember(MakeLocalVar("s", GetType("P")), "nope");' 'MakeMember: object is not a struct or union with that member'
bad 'MakeWhile(none, one);' 'MakeWhile: condition is NULL'
bad 'MakeDoWhile(one, none);' 'MakeDoWhile: condition is NULL'
bad 'MakeCond(none, one, one);' 'MakeCond: condition is NULL'
bad 'MakeCond(one, one, none);' 'MakeCond: else expression is NULL'
bad 'MakeSizeofType(NULL);' 'MakeSizeofType: type is NULL'
bad 'MakeAlignofType(NULL);' 'MakeAlignofType: type is NULL'
bad 'MakeSizeofExpr(none);' 'MakeSizeofExpr: expression is NULL'
bad 'MakeSubscript(none, one);' 'MakeSubscript: array is NULL'
bad 'MakeExprStmt(none);' 'MakeExprStmt: expression is NULL'
bad 'BlockAddStmt(MakeBlock(NULL, 0), none);' 'BlockAddStmt: statement is NULL'
bad 'BlockAddStmt(none, one);' 'BlockAddStmt: block is NULL'
bad 'FnSetBody(fn, none);' 'FnSetBody: body is NULL'
bad 'FnAddParam(fn, "q", NULL);' 'FnAddParam: type is NULL'
bad 'MakeFunction(NULL, it);' 'MakeFunction: name is NULL'
bad 'MakeFunction("g", NULL);' 'MakeFunction: return type is NULL'
bad 'FnPrototype("g", NULL);' 'FnPrototype: return type is NULL'
bad 'GlobalVar("g", NULL);' 'GlobalVar: type is NULL'
bad 'PublishNode((Obj *)NULL);' 'PublishNode: object is NULL'
bad 'MakeStruct(NULL);' 'MakeStruct: name is NULL'
bad 'MakeUnion(NULL);' 'MakeUnion: name is NULL'
bad 'MakeEnum(NULL);' 'MakeEnum: name is NULL'
bad 'MakeTypedef("T", NULL);' 'MakeTypedef: type is NULL'
bad 'StructAddField(GetType("int"), "f", it);' 'StructAddField: type is not a struct or union'
bad 'StructAddField(GetType("P"), "f", NULL);' 'StructAddField: field type is NULL'
bad 'CopyNode(none);' 'CopyNode: node is NULL'
bad 'InitArray(it);' 'InitArray: needs at least one element'
bad 'InitStruct(it, NULL, NULL, 0);' 'InitStruct: type is not a struct or union'

bad 'SwitchAddCase(none, one, one);' 'SwitchAddCase: switch is NULL'
bad 'SwitchAddCase(MakeSwitch(one), none, one);' 'SwitchAddCase: value is NULL'
bad 'SwitchAddCase(MakeSwitch(one), one, none);' 'SwitchAddCase: body is NULL'
bad 'SwitchAddCase(one, one, one);' 'SwitchAddCase: node is not a switch'
bad 'SwitchSetDefault(none, one);' 'SwitchSetDefault: switch is NULL'
bad 'SwitchSetDefault(MakeSwitch(one), none);' 'SwitchSetDefault: body is NULL'
bad 'SwitchSetDefault(one, one);' 'SwitchSetDefault: node is not a switch'
bad 'FnSetStatic(NULL, 1);' 'FnSetStatic: function is NULL'
bad 'FnSetInline(NULL, 1);' 'FnSetInline: function is NULL'
bad 'FnSetVariadic(NULL, 1);' 'FnSetVariadic: function is NULL'
bad 'AddAttribute(NULL, "noreturn");' 'AddAttribute: function is NULL'
bad 'AddAttribute(fn, NULL);' 'AddAttribute: attribute text is NULL'
bad 'GlobalVarSetStatic(NULL, 1);' 'GlobalVarSetStatic: variable is NULL'
bad 'GlobalVarSetInitData(NULL, "ab", 2);' 'GlobalVarSetInitData: variable is NULL'
bad 'GlobalVarSetInitData(GlobalVar("gv", it), NULL, 2);' 'GlobalVarSetInitData: data is NULL'
bad 'GlobalVarSetInitData(GlobalVar("gv", it), "ab", 0);' 'GlobalVarSetInitData: length is not positive'
bad 'EnumAddConstant(NULL, "X", 1);' 'EnumAddConstant: type is NULL'
bad 'EnumAddConstant(GetType("E"), NULL, 1);' 'EnumAddConstant: name is NULL'
bad 'EnumAddConstant(it, "X", 1);' 'EnumAddConstant: type is not an enum'
bad 'WithFn(NULL) { }' 'WithFn: function is NULL'
bad 'WithLoop(none) { }' 'WithLoop: loop is NULL'
bad 'Quote(NULL);' 'Quote: template is NULL'
bad 'QuoteN(NULL, NULL, 0);' 'QuoteN: template is NULL'
bad 'QuoteN("$1", NULL, 1);' 'QuoteN: nodes is NULL'
bad 'GetComptimeInt("nope");' "GetComptimeInt: no comptime variable 'nope'"
bad 'GetComptimeInt(NULL);' 'GetComptimeInt: name is NULL'
bad 'GetComptimeInt("cs");' "GetComptimeInt: 'cs' is a struct; use GetComptimeMember"
bad 'GetComptimeFloat("nope");' "GetComptimeFloat: no comptime variable 'nope'"
bad 'GetComptimeVar("nope");' "GetComptimeVar: no comptime variable 'nope'"
bad 'GetComptimePtr("nope");' "GetComptimePtr: no comptime variable 'nope'"
bad 'GetComptimeMember("cs", "zz");' "GetComptimeMember: 'cs' has no member 'zz'"
bad 'GetComptimeMember("cv", "w");' "GetComptimeMember: 'cv' is not a struct; use GetComptimeVar"
bad 'ConstexprValue("nope");' "ConstexprValue: 'nope' is not a constexpr global"
