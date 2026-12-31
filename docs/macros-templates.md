# Quote Templates in Generated Code

Using `Quote` inside generated bodies, loops and labels.

## Function context: `WithFn`

`Quote("return x;")` needs the enclosing function's return type to apply the implicit cast. Wrap the call in `WithFn(fn)` to provide it:

```c
[[cccc::comptime]] void generate_answer(void) {
    Obj *fn = MakeFunction("answer", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("return 42;"));
    }
}
generate_answer();
```

| Situation | `WithFn` |
|---|---|
| Template produces a `return` | Needed, for the return-type cast |
| Building a function from a file-scope call | Not needed for locals (`int x = 1;` in a template, `MakeLocalVar`, `MakeCompoundLiteral`): each function gets the ones its body uses, wherever they were quoted |
| A nested function in the template that uses variables around it | Required, otherwise it is a compile error. A block needs no wrapper in a file-scope call |
| Comptime macro running inside another function's body, building a different function | Required: otherwise the locals cannot be told apart from the caller's, and `FnSetBody` reports a compile error naming the missing wrapper[^with] |

```c
#include <cccc/reflection.h>
[[cccc::comptime]] Node *gen(void) {
    Obj *fn = MakeFunction("helper", GetType("int"));
    WithFn(fn) {   // required: gen() is running inside main()
        FnSetBody(fn, Quote("{ int a = 40; int b = 2; return a + b; }"));
    }
    PublishNode(fn);
    return Quote("0");
}
int helper(void);
int main(void) {
    int y = gen();
    return helper() + y;
}
```

## `break` and `continue` in builder loops

`MakeWhile`, `MakeFor` and `MakeDoWhile` give the loop its own `break`/`continue` targets. `Quote` parses its template immediately, so a `Quote` body passed to one is already parsed, with `break` bound to the surrounding loop, before the builder runs (C evaluates arguments first):

```c
Node *loop = MakeWhile(MakeIntLiteral(1), Quote("{ break; }"));   // stray break
```

Build the loop with a `NULL` body, then attach the template inside `WithLoop`:

```c
Node *loop = MakeWhile(MakeIntLiteral(1), NULL);
WithLoop(loop) {
    LoopSetBody(loop, Quote("{ break; }"));
}
```

`WithLoop` blocks nest with each other and with loops inside templates; each loop's targets are visible only within its own block.

## Labels in templates

`goto`, named labels, label addresses (`&&done`) and computed `goto *p` work inside `Quote` templates. Labels are **hygienic**:

| Rule | Example |
|---|---|
| A reference and a target in the same template bind, in any order | `&&fwd` before `fwd:` |
| Two expansions of one template get private copies | A `goto` in one never lands in the other |
| A `goto` whose target the template does not define resolves against the enclosing function | `Quote("goto cleanup;")` jumps to the function's `cleanup:` |
| The reverse does not work | The function cannot `goto` a label only a template defines: `use of undeclared label` |
| A `goto` out of the template runs the cleanups of the variables it leaves, the template's and the function's | See [Cleanup](attributes-cleanup.md) |

A function label whose only `goto` comes from a spliced template counts as used, so `-Wunused` decides after expansion. An unresolved label reaching code generation is an internal error, never silently wrong code.

[^with]: Without the wrapper, the generated function's locals would be built while the caller is the active function context.
