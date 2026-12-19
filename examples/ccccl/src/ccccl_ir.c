#include "ccccl_ir.h"

void ccccl_plan_init(CccclPlan *p) {
    p->expr_count = 0;
    p->fn_count   = 0;
    p->sym_count  = 0;
    p->error[0]   = '\0';
    p->has_error  = 0;
    p->error_pos  = 0;
    p->call_no    = 0;
}
