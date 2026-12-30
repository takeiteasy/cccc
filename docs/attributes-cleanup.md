# Cleanup, Constructor and Destructor

Scope-exit cleanup and program-lifetime hooks.

## `__attribute__((cleanup(fn)))` / `[[gnu::cleanup(fn)]]`

Registers a scope-exit callback `fn` for a local variable. When the variable
goes out of scope, `fn(&var)` is called automatically. `fn` must have the
signature `void fn(T *)` where `T` is the type of the variable. It may be
nested in the function that uses it, and then sees that function's variables.

```c
void cleanup_free(int **p) { free(*p); }

void example(void) {
    int *buf __attribute__((cleanup(cleanup_free))) = malloc(100 * sizeof(int));
    // buf is automatically freed when example() returns or the block exits
}
```

**What it applies to:** automatic variables only. On a declarator it covers
that variable; at the start of a declaration it covers every declarator:

```c
__attribute__((cleanup(rel))) int a, b;  // rel(&b), rel(&a)
int c __attribute__((cleanup(rel))), d;  // rel(&c) only
int *__attribute__((cleanup(rel))) p;    // rel(&p): after `*` it names p
__typeof__(c) e;                         // no cleanup: not inherited
int v[n] __attribute__((cleanup(rel)));  // VLA: rel(&v), a pointer to the array
```

The attribute is ignored on a typedef, struct member, parameter, function,
global, `extern` declaration or `static` local (`-Wattributes` warns
`'cleanup' attribute ignored`). In a type-name (cast, compound literal, `sizeof`, `typeof`), or as
a C23 `[[gnu::cleanup(fn)]]` after the type specifier or a `*`, it applies to
the type and is ignored (`'cleanup' attribute does not apply to types`).

**Call order:** LIFO — the last-declared variable is cleaned up first within a
scope. A jump out of a scope cleans up only the variables whose declaration it
has already passed:

```c
for (int i = 0; i < n; i++) {
    if (skip(i))
        break;  // buf not declared yet: no cleanup
    int *buf __attribute__((cleanup(cleanup_free))) = malloc(64);
}
```

A variable declared directly after a label, `case` or `default` belongs to the
enclosing block, and is cleaned up when that block is left.

**Scope exit paths covered:**

| Exit kind | Cleanup fires? |
|-----------|---------------|
| Natural block end (`}`) | ✓ |
| `return` | ✓ |
| `break` | ✓ |
| `continue` | ✓ |
| Named `goto` out of scope | ✓ |
| End of a `for` loop declaring the variable (`for (CLEANUP T v = ...; ...)` or `for (T v CLEANUP = ...; ...)`) | ✓ |
| End of a statement expression `({ ... })` (its value is copied first) | ✓ |
| `longjmp` | ✗ (matches GCC C-mode behavior) |

**Return value preservation:** when a non-void return is combined with cleanup
calls, the return value is preserved across cleanup invocations. For integer or
pointer returns, the value is saved via a stack push; for float/double returns,
a dedicated stack slot is used.

Under a native build, `--emit=expanded` and `--emit=lowered`, a cleanup variable
is declared where it appears in the source with the host compiler's own
`cleanup` attribute, so the native program runs the same cleanups. A guard
variable after it carries the attribute instead if its initializer contains a
jump or its cleanup function is nested.

**Static inline cleanup functions** referenced only through the attribute are
kept alive (not dead-stripped) by the liveness pass.

**Jumps:** a jump cleans up exactly the variables it leaves behind, latest
first: those initialized before the jump that are not alive at its target. A
jump out of a variable's own initializer does not clean it up. The same holds
for a jump into a sibling block, for a `goto` back to a label between two
variables, and when a macro supplies the jump, the variable or the label.
Jumping *into* the scope of a cleanup variable (past its declaration) is
ill-formed C and is diagnosed under `-Wattributes`, since the variable would be
uninitialized when its cleanup runs.

**Limitations:**

- `longjmp` does not trigger cleanup, matching GCC C-mode behavior.
- In a block `^{ ... }`, a nested cleanup function has to be defined in the same
  block, as for a call.

**`__has_attribute`:** returns `1` for `cleanup`.

---

## `__attribute__((constructor))` / `__attribute__((destructor))` / `[[gnu::constructor]]` / `[[gnu::destructor]]`

Registers a `void(void)` function to run before `main()` (constructor) or
after `main()` returns or an explicit `exit()` call (destructor). An
optional integer priority controls relative ordering among multiple
constructors/destructors:

```c
__attribute__((constructor)) void init(void) { /* runs before main() */ }
__attribute__((constructor(101))) void init_early(void) { /* lower number runs first */ }

__attribute__((destructor)) void fini(void) { /* runs after main() returns or exit() is called */ }
[[gnu::destructor(101)]] void fini_late(void) { /* higher number runs first */ }
```

**Ordering:** constructors run in ascending priority order (lower numbers
first); functions with no explicit priority form the default group and run
last. Destructors run in the reverse order — descending priority (higher
numbers first), with the default group running first. A simple stable sort
is used; CCCC does not replicate full ELF `.init_array` priority-band
semantics.

**Limitations:**

- Destructors run on a **normal return from `main()`** and on an explicit
  guest **`exit()`** call, in that same atexit-handlers-then-destructors
  order either way. `_Exit()` and `quick_exit()` do **not** run destructors
  (or atexit/at_quick_exit handlers) — matching GCC, which documents
  destructors as running "after `main` completes or `exit` is called", and
  ISO C (C23 7.24.4.4/7.24.4.7: `_Exit`/`quick_exit` terminate without
  running atexit handlers). `abort()` does not run them either.
- Constructors and destructors must have signature `void(void)` — the GCC
  extension allowing constructors to receive `argc`/`argv`/`envp` is not
  supported.
- Constructors/destructors only run around `main()` (`cc_run`). `cccc --testing`
  (`[[cccc::test]]` discovery) invokes test functions
  directly and does not go through `cc_run`, so they do not run in that mode.

**`__has_attribute`:** returns `1` for `constructor` and `destructor`.

**Native build:** the attribute is printed on the function, and the host's own
startup and exit code runs it, in the same order.

---
