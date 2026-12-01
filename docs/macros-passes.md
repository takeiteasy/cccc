# Typed passes

A pass is a comptime function that runs after the whole unit is parsed and its comptime calls are expanded. A function pass rewrites the checked body of each function; a unit pass sees the whole program and can add functions.

```c
[[cccc::comptime]] Node *trace_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "work") != 0)
        return NULL;                        // keep the body
    return Quote("{ puts(\"enter\"); $@1; }", NodeBody(FnBody(fn)));
}
[[cccc::comptime]] void install(void) {
    __builtin_register_pass(PASS_FUNCTION, __cccc_reflect(trace_pass));
}
install();

int work(void) { return 42; }
```

## Registering

`__builtin_register_pass(kind, pass)` takes `PASS_FUNCTION` or `PASS_UNIT` and a comptime function. It is an internal builtin: call it from a file-scope comptime call, as above, or from an attribute handler. Registering a function that is not comptime, an unknown kind or the same function twice for one kind is an error.

## Function passes

`Node *pass(Obj *fn)` runs once for every function that has a body.

| Result | Effect |
|---|---|
| `NULL` | The body stays |
| A statement or block | Becomes the body of `fn` |
| An expression | Error |

The new body is typed, its spliced labels are bound and its address-taken locals are marked, as for a parsed body. Locals the pass creates (`MakeLocalVarUnique`, a `Quote()` with declarations) belong to `fn`.

Passes run in registration order, so a later pass sees what an earlier one returned. The tree a pass reads is the one [walking function bodies](macros-ast-walk.md) describes, with comptime calls already expanded. Embed the old body with `$@1` and `NodeBody(FnBody(fn))`; `$1` with the block itself is not a statement.

## Unit passes

`void pass(void)` runs once, after every function pass. It reads the program with `GlobalCount()` and `GlobalAt(i)` and can generate functions and globals with the [builders](macros-builders.md).

```c
[[cccc::comptime]] void count_pass(void) {
    int n = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (ObjIsDefinition(GlobalAt(i)))
            n++;
    Obj *fn = MakeFunction("function_count", GetType("int"));
    FunctionSetBody(fn, MakeReturn(MakeIntLiteral(n)));
    PublishNode(fn);
}
```

Declare a generated function in the source so earlier code can call it (`int function_count(void);`).

## What passes see

| Case | Result |
|---|---|
| Functions a pass generates | Join the program; function passes do not run on them |
| `-m`, `-c=generated`, `-c=native` | The rewritten bodies are what is lowered |
| Comptime functions | Not part of the program, so passes do not see them |
| `GlobalCount()`, `GlobalAt(i)` | List the program's globals, not the compiler's string-literal globals (`.L..N`) |
