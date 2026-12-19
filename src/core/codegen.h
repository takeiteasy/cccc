#pragma once

#include "common.h"
#include "bytecode.h"

//
// codegen.c
//

void gen_function(VirtualMachine *vm, Obj *fn);
void cc_free_local_sets(VirtualMachine *vm, Obj *prog);
void gen(VirtualMachine *vm, Obj *prog);
// Note: gen_expr is now static in codegen.c with signature:
// static void gen_expr(VirtualMachine *vm, Node *node, int dest_reg);
