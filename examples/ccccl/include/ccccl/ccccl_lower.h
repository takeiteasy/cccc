/* ccccl_lower.h — form tree -> tree IR (ccccl_ir.h).
 *
 * Language surface (SectorLISP+):
 *   QUOTE ATOM EQ CAR CDR CONS COND IF LET PROGN PRINT
 *   + - * / MOD < =
 *   LAMBDA, LABEL, toplevel DEFINE.
 *
 * Scoping is lexical. A toplevel `(define (f params...) body)` becomes a
 * function whose C parameters are the Lisp parameters. A LAMBDA/LABEL has the
 * closure entry point `(captures, args)`; its free variables are captured
 * positionally. A bare toplevel function name in value position becomes a
 * closure over a thunk. An unresolved symbol is an error.
 */
#ifndef CCCCL_LOWER_H
#define CCCCL_LOWER_H

#include "ccccl_ir.h"
#include "ccccl_form.h"

#ifdef __cplusplus
extern "C" {
#endif

int ccccl_form_is_define(CccclForm *form);

/* Creates the CccclPlanFn for a `(define ...)` form, so every define is
 * visible before any body is lowered. */
CccclPlanFn *ccccl_declare_toplevel(CccclPlan *p, CccclForm *form);

/* Lowers a define's params and body into the CccclPlanFn
 * ccccl_declare_toplevel made for it. */
void ccccl_lower_toplevel_body(CccclPlan *p, CccclForm *form, CccclPlanFn *fn);

#ifdef __cplusplus
}
#endif

#endif /* CCCCL_LOWER_H */
