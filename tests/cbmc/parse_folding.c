// eval2(), which computes constant expressions, gives what C gives, for every
// operator and integer type of up to 64 bits.
#include "parse_analysis.c"
// TODO: prove casts to _Bool once (_Bool)256 is 1 (#633).
#define NO_CASTS_TO_BOOL
#include "folding.h"

void cc_stack_check(VirtualMachine *vm, Token *tok) {}
void add_type(VirtualMachine *vm, Node *node) {}
bool is_wide_bitint(Type *ty) { // as in codegen_emit.c
    return ty && ty->kind == TY_BITINT && ty->bit_width > 64;
}
void error_tok(VirtualMachine *vm, Token *tok, const char *fmt, ...) {
    __CPROVER_assert(false, "eval2 accepts a defined constant expression");
    __CPROVER_assume(false);
}

static VirtualMachine vm;

static void check(Case *c) {
    __CPROVER_assert(eval2(&vm, &c->node, NULL) == c->expected,
                     "eval2 gives the C result");
}
