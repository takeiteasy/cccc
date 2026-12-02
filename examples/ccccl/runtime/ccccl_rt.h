/* ccccl_rt.h — the runtime: what a program using a `lisp` block links.
 *
 * An LObj is an interned ATOM (NIL and T included), a PAIR, a fixnum INT or a
 * CLOSURE. It is opaque outside ccccl_rt.c; ccccl_rt_internal.h has the
 * layout.
 */
#ifndef CCCCL_RT_H
#define CCCCL_RT_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LObj LObj;

/* A closure receives its captured variables and its arguments, both as cons
 * lists. */
typedef LObj *(*CccclFn)(LObj *captures, LObj *args);

extern LObj *ccccl_nil; /* the NIL atom */
extern LObj *ccccl_t;   /* the T atom */

void ccccl_rt_init(void);

LObj *ccccl_intern(const char *name);
LObj *ccccl_int(long long v);

LObj *ccccl_cons(LObj *a, LObj *d);
LObj *ccccl_car(LObj *x);
LObj *ccccl_cdr(LObj *x);
LObj *ccccl_atom(LObj *x); /* -> ccccl_t if x is an atom, else ccccl_nil */
LObj *ccccl_eq(LObj *a, LObj *b);

/* Fixnum arithmetic/comparison. A non-INT operand is a runtime error
 * (ccccl_rt_fatal), not UB — this is a teaching demo, not a hardened VM. */
LObj *ccccl_add(LObj *a, LObj *b);
LObj *ccccl_sub(LObj *a, LObj *b);
LObj *ccccl_mul(LObj *a, LObj *b);
LObj *ccccl_div(LObj *a, LObj *b);
LObj *ccccl_mod(LObj *a, LObj *b);
LObj *ccccl_num_lt(LObj *a, LObj *b); /* -> t/nil */
LObj *ccccl_num_eq(LObj *a, LObj *b); /* -> t/nil */

/* nth(list, k): the runtime half of a closure's capture-by-index read.
 * Also used directly by generated code for positional argument unpacking
 * (`ccccl_nth(args, 0)`, ...). */
LObj *ccccl_nth(LObj *list, int k);

/* A closure over `fn`, capturing `captures` (an ordinary cons list built
 * at the closure's creation site — see ccccl_capture_set below for the
 * self-referential LABEL case). ccccl_apply builds a positional argument
 * cons list and calls fn(captures, args). */
LObj *ccccl_closure(CccclFn fn, LObj *captures);
LObj *ccccl_apply(LObj *f, LObj *args);

/* LABEL's own name is bound to the closure *inside its own body*, but the
 * capture list is built before the closure exists (see the README's
 * "LABEL" section). ccccl_capture_set patches slot `k` of an
 * already-built capture list in place after the closure is created.
 * ccccl_closure_self is the composed, self-contained form: `captures`
 * carries a placeholder (typically ccccl_nil) at index `self_slot`, and
 * the returned closure has already been patched into it — a single pure
 * expression at the call site, no separate statement to sequence after
 * ccccl_closure. */
void ccccl_capture_set(LObj *captures, int k, LObj *v);
LObj *ccccl_closure_self(CccclFn fn, LObj *captures, int self_slot);

void ccccl_print(LObj *x, FILE *out);

/* PRINT: `stdout` is a macro that a Quote() template cannot name. */
LObj *ccccl_print_stdout(LObj *x);

#ifdef __cplusplus
}
#endif

#endif /* CCCCL_RT_H */
