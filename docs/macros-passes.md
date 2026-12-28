# Typed passes

A pass is a comptime function that runs after the whole unit is parsed and its comptime calls are expanded. An analysis pass reads the body of each function, a function pass rewrites it, a variable pass sees each initialized variable of static storage, and a unit pass sees the whole program and can add functions.

```c
[[cccc::comptime]] Node *trace_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "work") != 0)
        return NULL;                        // keep the body
    return Quote("{ puts(\"enter\"); $1; }", FnBody(fn));
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(trace_pass));
}
install();

int work(void) { return 42; }
```

## Registering

`RegisterPass(kind, pass)` takes `PASS_ANALYSIS`, `PASS_FUNCTION`, `PASS_VARIABLE` or `PASS_UNIT` and a comptime function. Call it from a file-scope comptime call, as above, or from an attribute handler. Registering a function that is not comptime, an unknown kind or the same function twice for one kind is an error.

## Live sessions

| Where | Passes |
|---|---|
| REPL lines and `:load` | Analysis and function passes run on each function defined and each expression typed, variable passes on each variable initialized, from the line that registers them on |
| `:reload`, `--watch`, the debugger's `fix` | Analysis and function passes run on the functions that changed, variable passes on every variable of the file |
| `:type`, debugger `print` and conditions | None run |

Registering a unit pass in the REPL is an error: it reads a whole program, and a session never has one. A line that fails takes back the passes it registered. A reload that registers a pass again replaces it.

## Analysis passes

`void pass(Obj *fn)` runs once for every function that has a body, before any function pass, whatever order they were registered in. It sees the code as written and may not change it: a pass that does is an error.

Report problems with `MacroReportAt`, which goes on after the error, unlike `MacroErrorAt`. `MacroNoteAt` adds a note to the next report:

```c
[[cccc::comptime]] void one_return(Obj *fn) {
    Node *body = FnBody(fn), *first = NULL;
    for (int i = 0; i < BlockCount(body); i++) {
        Node *n = BlockAt(body, i);
        if (NodeKind(n) != NK_RETURN)
            continue;
        if (first) {
            MacroNoteAt(first, "the first one is");
            MacroReportAt(n, "'%s' returns twice", ObjName(fn));
        }
        first = n;
    }
}
```

```
prog.c:3:     return 2;
              ^ error: 'f' returns twice
  note: the first one is at prog.c:2:5
```

Every function is analysed before the compile stops, so one run shows all the errors. The [borrow checker](borrow.md) is an analysis pass.

## Function passes

`Node *pass(Obj *fn)` runs once for every function that has a body.

| Result | Effect |
|---|---|
| `NULL` | The body stays |
| A statement or block | Becomes the body of `fn` |
| An expression | Error |

The new body is typed, its spliced labels are bound and its address-taken locals are marked, as for a parsed body. Locals the pass creates (`MakeLocalVarUnique`, a `Quote()` with declarations) belong to `fn`.

Passes run in registration order, so a later pass sees what an earlier one returned. The tree a pass reads is the one [walking function bodies](macros-ast-walk.md) describes, with comptime calls already expanded. Embed the old body with `$1;` and `FnBody(fn)`.

## Variable passes

`void pass(Obj *var)` runs once for every variable of static storage that has an initializer: globals, `static` and `_Thread_local` variables, and compound literals. String literals are not passed over. An error at a node the pass builds, such as `MakeIntLiteral(0)`, points at the variable's declaration.

The initializer is finished data, read by byte offset:

| Call | Gives |
|---|---|
| `VarInitTarget(var, offset)` | The variable, function or string literal whose address is stored at `offset`, or `NULL` |
| `VarInitAddend(var, offset)` | The offset in bytes into that target |
| `VarInitInt(var, offset, size, &value)` | The integer stored there, sign-extended; false past the end or where an address is stored |

`VarInitExprs(var, out, capacity)` gives what was written instead: it fills `out` with up to `capacity` of the initializer's expressions, in memory order, and returns how many there are. An expression a range designator repeats counts once. Editing these nodes does not change the data.

```c
[[cccc::comptime]] void no_null(Obj *var) {
    if (TypeKind(ObjType(var)) == TK_PTR && !VarInitTarget(var, 0))
        MacroErrorAt(MakeIntLiteral(0), "'%s' starts out null", ObjName(var));
}
```

## Unit passes

`void pass(void)` runs once, after every function and variable pass. It reads the program with `GlobalCount()` and `GlobalAt(i)` and can generate functions and globals with the [builders](macros-builders.md).

```c
[[cccc::comptime]] void count_pass(void) {
    int n = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (ObjIsDefinition(GlobalAt(i)))
            n++;
    Obj *fn = MakeFunction("function_count", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(n)));
    PublishNode(fn);
}
```

Declare a generated function in the source so earlier code can call it (`int function_count(void);`).

## Editing a body in place

A function pass can change the body it reads instead of building a new one, then return `NULL`. The setters write one field of a node:

| Setter | Writes |
|---|---|
| `NodeSetLhs`, `NodeSetRhs` | An operand |
| `NodeSetCond`, `NodeSetThen`, `NodeSetElse`, `NodeSetInit`, `NodeSetInc` | A control-flow part; `NodeSetElse`, `NodeSetInit` and `NodeSetInc` take `NULL` to remove it |
| `NodeSetBody` | The statement list of a block |
| `NodeSetNext` | The node after this one in its list |
| `CallSetArg(call, i, arg)` | An argument, checked and converted against the parameter as in a written call |
| `ReplaceNode(old, new)` | Overwrites `old` with a copy of `new`, so every reference sees it |

```c
[[cccc::comptime]] Node *bump(Obj *fn) {
    Node *ret = BlockAt(FnBody(fn), 0);
    NodeSetRhs(StripImplicit(NodeLhs(ret)), MakeIntLiteral(41));
    return NULL;
}
```

After the pass the body is typed, its labels are bound and its address-taken locals are marked, as for a returned body. Types above a changed node are not recomputed, so replace a node with one of the same type. A new node that contains the node it goes into is an error; embed `CopyNode(old)` instead.

## What passes see

| Case | Result |
|---|---|
| Functions a pass generates | Join the program; analysis and function passes do not run on them |
| `--emit=expanded`, `--emit=lowered`, a native build | The rewritten bodies are what is lowered |
| Comptime functions | Not part of the program, so passes do not see them |
| `GlobalCount()`, `GlobalAt(i)` | List the program's globals, not the compiler's string-literal globals (`.L..N`) |

## Names in a pass

A pass applies to every input, whichever one registers it. A name it looks up (in a `Quote`, `VarRef` or `GetType`) means what it means in the file that registered the pass; a name that file lacks is looked up in the file of the function or variable being passed.

| The name is declared | It means |
|---|---|
| In the pass's file | That declaration, even if the other file has a `static` of the same name |
| Only in the file of the function passed | The one there, such as a hook each file supplies |
| In neither | An error |

A unit pass sees the names of its own file.

The same holds after a reload or the debugger's `fix`. A REPL session is one namespace: a pass sees every name defined in it.

## Plugins

`--plugin=NAME` loads a file of passes and attribute handlers into any compile, so a library ships a pass without the program naming it. A path is used as given; a bare name is the first `NAME.c` in the `-I` directories. The file compiles with the inputs, takes no part in naming the output and adds no code to the program.

A library that ships with cccc needs no file: `--plugin=checked` includes [`<cccc/checked.h>`](checked-pointers.md) in every input, `--plugin=borrow` [`<cccc/borrow.h>`](borrow.md), `--plugin=safec` [`<cccc/safec.h>`](safec.md), `--plugin=methods` [`<cccc/methods.h>`](methods.md), `--plugin=arguments` [`<cccc/arguments.h>`](arguments.md), `--plugin=constructors` [`<cccc/constructors.h>`](constructors.md), `--plugin=derive` [`<cccc/derive.h>`](derive.md), and `--plugin=operators` [`<cccc/operators.h>`](macros-operators.md).

```sh
cccc run --plugin=answer_pass prog.c
cccc -Ilibs --plugin=trace --plugin-opt=level=2 prog.c
```

`--plugin-opt=key=value` repeats; `PluginOption("key")` returns the last value given for the key, or `NULL`:

```c
[[cccc::comptime]] Node *trace_pass(Obj *fn) {
    const char *level = PluginOption("level");
    if (!level)
        return NULL;
    // ...
}
```

`plugin` is a [trust option](config.md#trust) because it runs code; `plugin-opt` is free. A plugin is the command-line form of [`UnitAddPassSource`](driver.md#units).
