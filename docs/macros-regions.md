# Regions

A region is a named mark on a stretch of source, such as "checked" code. A
comptime library declares one, sources turn it on and off, and the library asks
whether a declaration or node lies inside.

## Declaring a region

Put `region(...)` on the function that handles the declarations inside:

```c
#pragma cccc comptime include <stdio.h>

[[cccc::comptime(region("checked", "checked", "unchecked"))]]
void checked_decl(AttrTarget *target) {
    const char *name = AttrTargetName(target);
    printf("checked: %s\n", name ? name : "(unnamed)");
}
```

| Argument | Meaning |
|---|---|
| First | The region's name, one word |
| Second, optional | Attribute that turns it on: `@checked` |
| Third, optional | Attribute that turns it off: `@unchecked` |

The handler runs for each declaration named inside the region: globals, locals,
members, functions, return values, parameters and prototypes. It takes the
[attribute target](macros-attributes.md#custom-attributes) and no other
argument, and runs once the enclosing file-scope declaration is complete.
Typedefs, tags and declarations in comptime code are not reported.

## Marking with attributes

An attribute marks the whole declaration or block it is on:

```c
@checked int *g;                      // the declaration
@checked void f(int *p) {             // the function, parameters included
    @unchecked { int *raw = p; }      // the inner mark wins
}
void h(void) @checked { }             // after the parameters too
```

It goes on a declaration, a `{ }` block or an expression statement. On an `if`,
a loop, a member or a parameter it is a compile error. A block at the REPL
prompt goes inside a function.

The attributes work in any file, including one whose library arrives with
`--plugin`. A library's pragmas need an `#include`, as its syntax macros do.

## Marking from a handler

| Call | Where | Effect |
|---|---|---|
| `TokMarkRegion(tokens, "name", on)` | any [syntax](macros-syntax.md) or [pragma](macros-pragmas.md) handler | returns the tokens marked; keeps marks already inside |
| `RegionSet("name", on)` | line pragma handler | from the pragma to the end of its file |
| `RegionPush("name")` | line pragma handler | saves the value at the pragma; an error if never popped in the same file |
| `RegionPop("name")` | line pragma handler | restores the value last saved in the same file; an error if there is none |

```c
[[cccc::comptime(pragma("checked", "on"))]]
Token *checked_on(TokCursor *args) {
    RegionSet("checked", 1);
    return TokRest(args);
}
```

A pragma's mark covers its own file only: not the headers it includes (also
those included between `begin` and `end`), not the other inputs. At the REPL, a
`RegionSet`, `RegionPush` or `RegionPop` in a `:load`-ed file reaches the end of
that file, and one typed at the prompt covers only its own entry. A macro used in the file counts as part of it, wherever it is
defined. What a syntax macro generates belongs to the region it is used in,
unless the handler marks it.

## Asking

| Call | Returns 1 when |
|---|---|
| `NodeRegion(node, "name")` | the node is written inside the region |
| `ObjRegion(obj, "name")` | the function or variable is declared inside it |

Code built with `Quote` or the builders is in no region.
