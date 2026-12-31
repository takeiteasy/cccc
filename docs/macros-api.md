# Macro API Reference

Lookup tables for the comptime API.

## API Reference

### Handle Conversions

`Token`, `Node`, `Type`, `Obj`, `Member`, `EnumConstant`, `TokCursor`, `TokenSeq`, `Reader`
and `AttrTarget` pointers are distinct handles. In comptime code a mix-up is a
compile error:

| Conversion | Allowed |
|---|---|
| `Node *` to `Node *`, `void *` or `bool` | yes |
| `void *`, `NULL`, `0` or `nullptr` to `Node *` | yes |
| `Type *` to `Node *` | no |
| a number or other pointer to `Node *` | no |
| `Node *` to a number or other pointer (`int`, `char *`) | no |

````c
[[cccc::comptime]]
Node *or_zero(Node *x) {
    bool present = x != NULL; // not `int present = x;`
    return present ? x : MakeIntLiteral(0);
}
````

An explicit cast converts anything; a wrong handle then fails in the builtin
that receives it.

### Type APIs

| Convenience macro | Description |
|-------------------|-------------|
| `FindType(name)` | Find a type by typedef name, tag, or `"struct X"`/`"union X"`/`"enum X"` |
| `TypeExists(name)` | Test whether a type name exists |
| `GetType(name)` | Get a base type (any spelling, e.g. `"unsigned char"`, `"long long"`), typedef, or tag; hard error if the name does not resolve |
| `TypeKind(ty)` | Get `TypeKind` |
| `TypeSize(ty)` | Get size in bytes |
| `TypeAlign(ty)` | Get alignment in bytes |
| `TypeIsUnsigned(ty)` | Test unsigned integer type |
| `TypeIsConst(ty)` | Test const-qualified type |
| `TypeIsVolatile(ty)` / `TypeIsAtomic(ty)` | Test a `volatile` or `_Atomic` type |
| `TypeIsVector(ty)` | Test a vector type, whose kind is `TK_ARRAY` |
| `TypeBitWidth(ty)` | The width of an integer type, `N` for `_BitInt(N)`, or 0 |
| `TypeBase(ty)` | Get the base type of a pointer or array, or the part type of a complex number |
| `TypeArrayLen(ty)` | Get array length, or `-1` |
| `TypeVlaLen(ty)` | Length of a variable-length array type as a `Node *`, or `NULL` (also for `[*]`) |
| `TypeReturnType(ty)` | Get the return type of a function or block type |
| `TypeParamCount(ty)` | Count the parameters of a function or block type |
| `TypeParamAt(ty, i)` | Get a parameter type of a function or block type |
| `TypeIsVariadic(ty)` | Test a variadic function or block type |
| `TypeName(ty)` | Get a type name when available — for a tagged struct/union/enum, always the tag (never a typedef alias spelling, even when looked up by one); otherwise the typedef name (`mylong`), else the spelling of a builtin scalar (`unsigned long`), else `NULL` (pointers, arrays, untagged aggregates with no typedef) |
| `MakePointer(base)` | Create pointer type |
| `MakeArray(base, len)` | Create array type |

### Enum APIs

| Convenience macro | Description |
|-------------------|-------------|
| `EnumCount(ty)` | Count enum constants |
| `EnumAt(ty, i)` | Get enum constant at index |
| `EnumFind(ty, name)` | Find enum constant by name |
| `EnumConstantName(ec)` | Get enum constant name |
| `EnumConstantValue(ec)` | Get enum constant value |
| `EnumName(ty)` | Get enum type name |
| `EnumValueCount(ty)` | Count enum values |
| `EnumValueName(ty, i)` | Get enum value name |
| `EnumValue(ty, i)` | Get enum value |

### Struct And Union APIs

| Convenience macro | Description |
|-------------------|-------------|
| `StructMemberCount(ty)` | Count members |
| `StructMemberAt(ty, i)` | Get member at index |
| `StructMemberFind(ty, name)` | Find member by name |
| `MemberName(m)` | Get member name |
| `MemberType(m)` | Get member type |
| `MemberOffset(m)` | Get member offset; for a bit-field of a packed or `#pragma pack` struct, the byte that holds its first bit |
| `MemberIsBitfield(m)` | Test bitfield member |
| `MemberBitfieldWidth(m)` | Get bitfield width |

### Global Symbol APIs

| Convenience macro | Description |
|-------------------|-------------|
| `FindGlobal(name)` | Find global object |
| `GlobalCount()` | Count globals |
| `GlobalAt(i)` | Get global at index |
| `ObjName(obj)` | Get object name |
| `ObjType(obj)` | Get object type |
| `ObjIsFunction(obj)` | Test function object |
| `ObjIsDefinition(obj)` | Test definition |
| `ObjIsStatic(obj)` | Test static linkage |

### AST Builder APIs

| Convenience macro | Description |
|-------------------|-------------|
| `MakeIntLiteral(val)` | Integer literal |
| `MakeFloatLiteral(val)` | Floating-point literal |
| `MakeStringLiteral(str)` | String literal |
| `StringLiteralValue(node)` | Text of a string literal argument, or `NULL` |
| `ConstIntValue(node, &out)` | Stores an integer constant expression argument in `out`; false if it is not one |
| `ConstUIntValue(node, &out)` | Like `ConstIntValue` into a `uint64_t`; accepts values up to `UINT64_MAX`, false for a negative signed value |
| `MakeVarRef(name)` | Variable reference; an unknown name stops the compile |
| `MakeParamRef(fn, name)` | Generated function parameter reference |
| `Gensym(prefix)` | Unique arena-allocated symbol name using `__builtin_gensym` |
| `PluginOption(key)` | The value of `--plugin-opt=key=value`, or `NULL` ([plugins](macros-passes.md#plugins)) |
| `MacroExpand1(node)` | Single-step macro expansion (identity if not a macro call) |
| `MacroExpand(node)` | Full macro expansion — repeats until the top-level form is stable |
| `CurrentToken()` | The active macro call site, as a one-token list |
| `SyntheticToken(label)` | Opaque synthetic token for generated diagnostics |
| `TokenFromNode(node)` | A node's source token, as a one-token list |
| `SetToken(node, tok)` | Attach a token to a node and return the node |
| `CopyLocation(dst, src)` | Copy source location from one node to another |
| `CopyNode(node)` | Deep copy of an expression or statement tree (labels, `switch`, declarations, `cleanup` variables and VLAs included), for linking into a second list |
| `Quote(tmpl, ...)` | Parse a C template string, splicing `$N`/`$@N` argument nodes, immediately |
| `QuoteN(tmpl, nodes, count)` | Array-form `Quote`; validates the splice count; `nodes` may be NULL only when `count` is 0 |
| `NodeList(arr, count)` | Build a `->next`-linked node chain from an array for use as a `$@k` splice argument; none of the `count` nodes may be NULL |
| `MakeBinary(op, l, r)` | Binary expression |
| `MakeUnary(op, operand)` | Unary expression. `NK_ADDR` takes only what `&` takes: for the result of a call, assign it to a `MakeLocalVarUnique(ty)` first |
| `MakeCast(expr, ty)` | Cast expression |
| `MakeAssign(target, value)` | Assignment expression; an error unless `target` can be assigned to |
| `MakeMember(obj, name)` | Struct/union member expression, with its type |
| `MakeSubscript(arr, idx)` | Array subscript expression (`arr[idx]`) |
| `CompoundLiteral(ty, ...)` | Positional compound literal; stack-local in function scope, static global outside `WithFn` |
| `InitArray(elem_ty, ...)` | Array compound literal with explicit element type; length inferred from argument count |
| `InitStruct(ty, fields, values, n)` | Designated struct/union init; unspecified members are zero |
| `MakeFuncCall(callee, args, n)` | Function call expression, checked like a written call: arity, argument conversions, struct and union compatibility, `error`/`warning` attributes and format, `nonnull` and sentinel checks. The callee must be a function and none of the `n` arguments may be NULL |
| `VarargAsArray()` | Borrowed inline variadic argument array for forwarding |
| `MakeReturn(expr)` | Return statement |
| `MakeBlock(stmts, count)` | Compound statement; none of the `count` statements may be NULL |
| `BlockAddStmt(block, stmt)` | Append a statement to a block |
| `MakeIf(cond, then_body, else_body)` | If statement |
| `MakeSwitch(cond)` | Switch statement |
| `SwitchAddCase(sw, value, body)` | Add switch case |
| `SwitchSetDefault(sw, body)` | Set switch default |
| `MakeExprStmt(expr)` | Expression statement |
| `MakeLocalVar(name, ty)` | Named local variable |
| `MakeLocalVarUnique(ty)` | Hygienic temporary local |
| `MakeWhile(cond, body)` | While loop |
| `MakeFor(init, cond, inc, body)` | For loop |
| `MakeDoWhile(body, cond)` | Do-while loop |
| `WithLoop(loop) { ... }` | Set `loop` as the current loop context for the block so a `Quote()` template built inside it resolves `break`/`continue` against `loop` |
| `LoopSetBody(loop, body)` | Set `loop`'s body; use it inside `WithLoop(loop)` so a `Quote` body binds `break`/`continue` to `loop` |

### Function Builder APIs

| Convenience macro | Description |
|-------------------|-------------|
| `PublishNode(obj_or_type)` | Publish a generated function/global in current scope; accepted as a no-op for generated types |
| `PublishNodeAt(obj_or_type, tok)` | Publish with an explicit diagnostic token |
| `MakeFunction(name, ret_type)` | Create a function object |
| `FnAddParam(fn, name, ty)` | Add function parameter |
| `MakeMarked(ty, "noescape")` | A copy of a type with an attribute, for such a parameter. Its handler does not run |
| `FnSetBody(fn, body)` | Set function body |
| `FnSetStatic(fn, flag)` | Set static linkage |
| `FnSetInline(fn, flag)` | Set inline flag |
| `FnSetVariadic(fn, flag)` | Set variadic flag |
| `WithFn(fn) { ... }` | Set `fn` as the current function context for the block so `Quote("return x;")` applies the correct return-type cast |

### Switch Builder Rules

`SwitchAddCase`'s `value` must be a compile-time constant expression (it is
constant-folded the same way a hand-written `case` label is). A case value
that collides with one already added to the same switch, or a second
`SwitchSetDefault` call on the same switch, is a compile error -- matching the
diagnostics a hand-written `switch`/`case`/`default` gets for duplicate or
overlapping case values and multiple default labels.

### Token APIs

A `Token *` is a token list, and `NULL` is the empty one. Write one with a [token quote](macros-quoting.md#token-quotes) or `Tokenize`. A token tree is one token or a balanced `(...)`, `[...]` or `{...}` group.

| Convenience macro | Description |
|-------------------|-------------|
| `Tokenize(src)` | Source text to a token list; not preprocessed, directives are an error |
| `TokOpen(t)` | `TokCursor *` at the start of a list |
| `TokPeek(c)` / `TokNext(c)` | Look at / take one tree; `NULL` at the end |
| `TokExpectIdent(c)` | Take an identifier (not a keyword) |
| `TokExpectPunct(c, "p")` | Take one punctuator; a bracket steps into or out of its group |
| `TokExpectList(c)` / `TokExpectBlock(c)` / `TokExpectArray(c)` | Take a whole `(...)` / `{...}` / `[...]` group |
| `TokRest(c)` | Take the rest of the current group |
| `TokUntil(c, "p")` | Take the trees before `p`, at least one; `p` stays |
| `TokExpectExpr(c, "p")` | `TokUntil` for one expression: a `,` or `;` before `p` fails, and a `:` closing a `?` does not end it |
| `TokExpectType(c)` | Take a type name (`Vec2`, `struct S *`) and return its `Type *` |
| `TokAtEnd(c)` | The current group or list has no more tokens |
| `TokError(c, msg)` | Fatal error at the cursor |
| `TokToplevel(t)` | In a syntax macro or reader: emit `t` at file scope, before the declaration holding the use |
| `ReaderError(r, offset, msg)` | In a reader: fatal error at the byte of its text at `offset` |
| `TokText(t)` | Spelling of the first token, backtick delimiters included |
| `TokRename(t, "x")` | An identifier `x` at the position of the first token |
| `TokKind(t)` | `TOKEN_IDENT`, `_KEYWORD`, `_PUNCT`, `_NUM`, `_STR`, `_CHAR`, `_RAW` or `_EOF` |
| `TokIs(t, "x")` | The first token is spelled `x` (digraphs match their punctuator) |

Taken trees are copies. A failed `TokExpect*` is a compile error, except in a syntax macro.

Register functions that use these with `syntax(...)` ([syntax macros](macros-syntax.md)) or `reader(...)` ([readers](macros-readers.md)).

```c
// Inside a comptime function.
TokCursor *c = TokOpen(Tokenize("(a, b) c"));
TokExpectPunct(c, "(");          // now inside the group
Token *inner = TokRest(c);       // a , b
TokExpectPunct(c, ")");          // back out
Token *last = TokExpectIdent(c); // c
```

### Token Lists

A `TokenSeq *` is a list of token lists: what a [repeated capture](macros-syntax-repeat.md) matched, or one a handler builds.

| Convenience macro | Description |
|-------------------|-------------|
| `TokSeqLen(s)` | Number of entries |
| `TokSeqAt(s, i)` | Entry `i`, `NULL` for an empty one; an index outside the list is an error |
| `TokSeqNew()` | An empty list |
| `TokSeqAdd(s, t)` | Append a `Token *`, which may be `NULL` |
| `TokSeqSeqAt(s, i)` / `TokSeqAddSeq(s, inner)` | The same for a list of `TokenSeq *` |

### Global Variable Builder APIs

| Convenience macro | Description |
|-------------------|-------------|
| `GlobalVar(name, ty)` | Create a global variable definition |
| `GlobalVarSetInitData(var, data, len)` | Set raw initial data (`len` must equal `ty->size`) |
| `GlobalVarSetStatic(var, flag)` | Set internal linkage (file-scope `static`) |

### Registration APIs

| Convenience macro | Description |
|-------------------|-------------|
| `RegisterPass(kind, pass)` | Add a function or unit pass ([passes](macros-passes.md)) |
| `RegisterMemberHook(ty, member, hook)` | Answer `x.member(...)` with a comptime function, on a type that has no such member |
| `TypeOperator(ty, "==")` | The function that is the [operator](operators.md) for two `ty` operands, or `NULL` |
| `TypeMethod(ty, "hash")` | The method of that name, or `NULL`. After a `NULL` from either, defining one later is an error, because what was generated does without it |
| `TypeMethodSoFar(ty, "hash")` | The same, but the method may still be defined later |
| `TypeStaticMethod(ty, "make")` | The same as `TypeMethod`, for a static method |
| `RegisterMethod(fn, ty, name)` | Make `x.name(...)` and `T.name(...)` call `fn` ([methods](methods.md)) |
| `RegisterStaticMethod(fn, ty, name)` | Make `T.name(...)` call `fn` |
| `RegisterConstructor(fn)` | Make `T(...)` call `fn`, which returns `T` ([constructors](constructors.md)) |

### Node Setters

| Convenience macro | Description |
|-------------------|-------------|
| `NodeSetLhs(n, c)` / `NodeSetRhs(n, c)` | Replace an operand |
| `NodeSetCond(n, c)` / `NodeSetThen(n, c)` / `NodeSetElse(n, c)` | Replace a control-flow part |
| `NodeSetInit(n, c)` / `NodeSetInc(n, c)` | Replace a `for` initialiser or increment |
| `NodeSetBody(n, c)` / `NodeSetNext(n, c)` | Replace a block's statement list, or the following node |
| `CallSetArg(call, i, arg)` | Replace argument `i`, checked against the parameter |
| `ReplaceNode(old, new)` | Overwrite `old` with a copy of `new` |

See [passes](macros-passes.md#editing-a-body-in-place).

### Node Kinds

`NodeKind` has one `NK_*` constant per compiler node kind. `NodeKind(n)`
returns one when walking a function body
([macros-ast-walk.md](macros-ast-walk.md)); `MakeBinary()` and `MakeUnary()`
take these:

```c
NK_ADD, NK_SUB, NK_MUL, NK_DIV, NK_MOD, NK_NEG
NK_BITAND, NK_BITOR, NK_BITXOR, NK_BITNOT, NK_SHL, NK_SHR
NK_EQ, NK_NE, NK_LT, NK_LE
NK_NOT, NK_LOGAND, NK_LOGOR
NK_ASSIGN, NK_ADDR, NK_DEREF, NK_COMMA
```

## Attribute Syntax

Both C23 attribute syntax and GNU attribute syntax are accepted everywhere:

| C23 form | GNU form |
|----------|----------|
| `[[cccc::comptime]]` | `__attribute__((comptime))` |

These guides and the examples use `[[cccc::comptime]]`.

## Constraints

- Macro declarations accept at most 8 fixed parameters. A trailing `...`
  variadic tail can receive additional call-site arguments.
- Macro code runs at compile time and cannot inspect runtime values.
- Global-generation macros compile before the main parse. They can see safe
  file-scope declarations from preprocessed includes and source. An ordinary
  C function the comptime code calls has its body compiled into the macro VM
  on demand, as long as that function is *defined* in one of the source files
  cccc is given; a function that is only declared (its definition compiled
  and linked separately, or missing entirely) still cannot be called from
  comptime code, and a body that fails to compile in the isolated comptime
  context is a compile error. A constant-initialized global declared in the
  main source file is visible (its snapshot value, not a live reference — see
  [What comptime code can see](macros-execution.md#what-comptime-code-can-see));
  any other initialized global is not.
- Global-generation macros run before the main parse, so generated definitions
  are visible everywhere. Inline macros expand at the call site and follow
  normal C declaration rules for any side-effect definitions they emit.
- `PublishNode(obj)` publishes generated functions and globals in the current
  parser scope. Generated struct/union/enum/typedef types already self-publish,
  and `PublishNode(type)` is accepted as a no-op.
- `void` macros cannot be used in expression position; doing so is a compile
  error.
