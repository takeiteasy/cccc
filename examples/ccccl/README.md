# ccccl

A small Lisp compiled to C at compile time by a cccc
[reader](../../docs/macros-readers.md). Each `define` in a `lisp` block becomes
a C function.

````c
#include "ccccl_comptime.c"
#include "ccccl_rt.c"

lisp```
    (define (append x y)
      (cond ((eq x nil) y)
            (t (cons (car x) (append (cdr x) y)))))```

int main(void) {
    ccccl_rt_init();   // before any Lisp call
    LObj *a = ccccl_cons(ccccl_intern("A"), ccccl_nil);
    ccccl_print(append(a, a), stdout);   // (A A)
    return 0;
}
````

Build with the include paths:

```sh
cccc run -Iexamples/ccccl/include/ccccl -Iexamples/ccccl/runtime \
     -Iexamples/ccccl/src main.c
```

## Language

| Form | Meaning |
|---|---|
| `(define (f a b) body)` | A function `LObj *f(LObj *a, LObj *b)`; the only toplevel form |
| `quote atom eq car cdr cons` | Symbols and lists |
| `cond if let progn print` | Control flow, binding, output |
| `+ - * / mod < =` | Integer arithmetic and comparison |
| `lambda`, `label` | Closures, with lexical capture |

- Names are mangled to C: `reverse-acc` is `reverse_acc`, `nil?` is `nil_p`.
- A self tail call is a loop.
- Each block is separate: it cannot call another block's defines, though C
  code can call all of them.
- Errors point at the offending form inside the block.

## Files

| File | Holds |
|---|---|
| `src/ccccl_comptime.c` | The `lisp` reader and C emitter |
| `src/ccccl_form.c` | S-expression reader |
| `src/ccccl_lower.c`, `src/ccccl_ir.c` | Forms to a tree IR |
| `runtime/ccccl_rt.c` | Values, lists, closures; link this |
| `include/ccccl/` | Comptime-side declarations |

`tests/suites/test_suite_reader_lisp.c` exercises each form.

## Limits

- Operand counts are not checked: `(car)` ends in `compile-time macro
  'ccccl_lisp' aborted` rather than naming the form
  ([#58](https://github.com/takeiteasy/cccc/issues/58)).
- Fixed-size arenas (`CL_MAX_*`, `CCCCL_RT_*`): 64 functions and 4096
  expressions per block, no garbage collection.
