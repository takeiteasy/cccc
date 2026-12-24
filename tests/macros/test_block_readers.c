#include <cccc/reflection.h>

// The call and function type readers accept blocks.

int handled = 0;

@comptime(attribute("positive")) void positive(AttrTarget *target) {
    Type *owner = AttrTargetOwner(target);
    if (AttrTargetKind(target) != ATTR_TARGET_PARAM ||
        TypeParamCount(owner) != 2 ||
        TypeParamAt(owner, AttrTargetParamIndex(target)) !=
            AttrTargetType(target))
        MacroErrorAt(0, "wrong target for '%s'", AttrTargetName(target));
}

// Adds one to the last argument of every block call.
@comptime void bump(Node *n) {
    if (NodeKind(n) == NK_BLOCK_CALL) {
        Type *type = NodeType(CallCallee(n));
        int   last = CallArgCount(n) - 1;
        if (TypeKind(type) != TK_BLOCK || TypeIsVariadic(type) ||
            TypeParamCount(type) != CallArgCount(n) ||
            TypeKind(TypeReturnType(type)) != TK_INT ||
            TypeKind(TypeParamAt(type, last)) != TK_INT)
            MacroErrorAt(n, "wrong block type");
        Node *arg = CallArgAt(n, last);
        CallSetArg(n, last, Quote("$1 + 1", CopyNode(arg)));
    }
    for (int i = 0; i < NodeChildCount(n); i++)
        bump(NodeChildAt(n, i));
}

@comptime Node *pass(Obj *fn) {
    bump(FnBody(fn));
    return 0;
}
@comptime void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(pass));
}
install();

int main(void) {
    int (^mul)(int a @positive, int b @positive) =
        ^(int a @positive, int b @positive) {
          return a * b;
        };
    int nested(int a @positive, int b @positive) {
        return a + b;
    }
    return mul(2, 20) + nested(0, 0);
}
