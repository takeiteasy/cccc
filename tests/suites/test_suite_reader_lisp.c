// CCCC_FLAGS: --testing -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime -Iexamples/ccccl/src
// examples/ccccl: a Lisp compiled to C by the `lisp` reader.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#include <stdbool.h>
#include <stdio.h>

#include "ccccl_comptime.c"
#include "ccccl_rt.c"

lisp```
    (define (append x y)
      (cond ((eq x nil) y)
            (t (cons (car x) (append (cdr x) y)))))
    (define (letters) (quote (e f g)))
    (define (reverse-acc xs acc)
      (cond ((eq xs nil) acc)
            (t (reverse-acc (cdr xs) (cons (car xs) acc)))))
    (define (fib n)
      (if (< n 2)
          n
          (+ (fib (- n 1)) (fib (- n 2)))))```

// A second block has its own symbol accessors and lambdas.
lisp```
    (define (evenp x) (cond ((eq x nil) t) (t (oddp (cdr x)))))
    (define (oddp x) (cond ((eq x nil) nil) (t (evenp (cdr x)))))
    (define (head x) ((lambda (l) (car l)) x))
    (define (make-adder n) (lambda (x) (+ x n)))
    (define (square x) (* x x))
    ;; A define in value position goes through its thunk.
    (define (get-square) square)
    (define (letsum a b)
      (let ((s (+ a b)))
        (progn (print s) s)))
    (define (tag) (quote done))```

#pragma cccc reader lisp "reader_lisp_input.lisp"

static bool same(LObj *a, LObj *b) {
    if (ccccl_eq(a, b) == ccccl_t)
        return true;
    return ccccl_atom(a) == ccccl_nil && ccccl_atom(b) == ccccl_nil &&
           same(ccccl_car(a), ccccl_car(b)) &&
           same(ccccl_cdr(a), ccccl_cdr(b));
}

// "ABC" is the list (A B C).
static LObj *syms(const char *names) {
    ccccl_rt_init();
    if (!*names)
        return ccccl_nil;
    char one[2] = {*names, 0};
    return ccccl_cons(ccccl_intern(one), syms(names + 1));
}

static LObj *arg(LObj *x) {
    return ccccl_cons(x, ccccl_nil);
}

[[cccc::test]]
void lisp_append(void) {
    LObj *xs = syms("AB"), *ys = syms("CD");
    AssertEq(same(append(append(xs, ys), letters()), syms("ABCDEFG")), true);
}

[[cccc::test]]
void lisp_reverse(void) {
    AssertEq(same(reverse_acc(syms("ABCD"), ccccl_nil), syms("DCBA")), true);
}

[[cccc::test]]
void lisp_fib(void) {
    ccccl_rt_init();
    AssertEq(same(fib(ccccl_int(10)), ccccl_int(55)), true);
}

[[cccc::test]]
void lisp_mutual_recursion(void) {
    LObj *xs = syms("ABCD");
    AssertEq(evenp(xs) == ccccl_t, true);
    AssertEq(oddp(xs) == ccccl_nil, true);
}

[[cccc::test]]
void lisp_lambda_head(void) {
    AssertEq(head(syms("AB")) == ccccl_intern("A"), true);
}

[[cccc::test]]
void lisp_closures(void) {
    ccccl_rt_init();
    LObj *add5 = make_adder(ccccl_int(5));
    AssertEq(same(ccccl_apply(add5, arg(ccccl_int(37))), ccccl_int(42)), true);
    LObj *sq = get_square();
    AssertEq(same(ccccl_apply(sq, arg(ccccl_int(6))), ccccl_int(36)), true);
}

[[cccc::test]]
void lisp_let_progn(void) {
    ccccl_rt_init();
    AssertEq(same(letsum(ccccl_int(3), ccccl_int(4)), ccccl_int(7)), true);
    puts(""); // ends the line `print` wrote
    AssertEq(tag() == ccccl_intern("DONE"), true);
}

[[cccc::test]]
void lisp_from_a_file(void) {
    ccccl_rt_init();
    AssertEq(same(flip(ccccl_int(1), ccccl_int(2)),
                  ccccl_cons(ccccl_int(2), ccccl_int(1))),
             true);
}
