# Macro API Reference

Lookup tables for the comptime API.

## API Reference

### Type APIs

| Convenience macro | Description |
|-------------------|-------------|
| `FindType(name)` | Find a typedef, struct, union, or enum by name |
| `TypeExists(name)` | Test whether a type name exists |
| `GetType(name)` | Get a base type (any spelling, e.g. `"unsigned char"`, `"long long"`), typedef, or tag; hard error if the name does not resolve |
| `TypeKind(ty)` | Get `TypeKind` |
| `TypeSize(ty)` | Get size in bytes |
| `TypeAlign(ty)` | Get alignment in bytes |
| `TypeIsUnsigned(ty)` | Test unsigned integer type |
| `TypeIsConst(ty)` | Test const-qualified type |
| `TypeBase(ty)` | Get pointer or array base type |
| `TypeArrayLen(ty)` | Get array length, or `-1` |
| `TypeReturnType(ty)` | Get function return type |
| `TypeParamCount(ty)` | Count function parameters |
| `TypeParamAt(ty, i)` | Get function parameter type |
| `TypeIsVariadic(ty)` | Test variadic function type |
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
| `MemberOffset(m)` | Get member offset |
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
| `MakeVarRef(name)` | Variable reference |
| `MakeParamRef(fn, name)` | Generated function parameter reference |
| `Gensym(prefix)` | Unique arena-allocated symbol name using `__builtin_gensym` |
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
| `MakeUnary(op, operand)` | Unary expression |
| `MakeCast(expr, ty)` | Cast expression |
| `MakeAssign(target, value)` | Assignment expression |
| `MakeMember(obj, name)` | Struct/union member expression |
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
| `TokAtEnd(c)` | The current group or list has no more tokens |
| `TokError(c, msg)` | Fatal error at the cursor |
| `TokToplevel(t)` | In a syntax macro or reader: emit `t` at file scope, before the declaration holding the use |
| `ReaderError(r, offset, msg)` | In a reader: fatal error at the byte of its text at `offset` |
| `TokText(t)` | Spelling of the first token, backtick delimiters included |
| `TokKind(t)` | `TOKEN_IDENT`, `_KEYWORD`, `_PUNCT`, `_NUM`, `_STR`, `_CHAR`, `_RAW` or `_EOF` |
| `TokIs(t, "x")` | The first token is spelled `x` (digraphs match their punctuator) |

Taken trees are copies. A failed `TokExpect*` is a compile error, except in a syntax macro.

A comptime function registered with `syntax("name")` is a syntax macro: each later `name` in runtime code is replaced by what the function returns. Its cursor starts after the name, and a failed `TokExpect*` tries the next function registered for the name. Declare things by returning their source, with `TokToplevel`, or with the AST builders: what they build is declared before the declaration holding the use, so it can use the typedef names declared above it.[^tags]

```c
[[cccc::comptime(syntax("unless"))]]
Token *unless(TokCursor *c) {
    Token *cond = TokExpectList(c);
    Token *body = TokExpectBlock(c);
    return `if (!${cond}) ${body}`;
}

unless (n > 0) { puts("empty"); }
```

Written as a pattern, the same macro takes one `Token *` per capture, matched to parameters by name:

```c
[[cccc::comptime(syntax("unless ($cond:expr) $body:block"))]]
Token *unless(Token *cond, Token *body) {
    return `if (!(${cond})) ${body}`;
}
```

A comptime function registered with `reader("name")` is a reader: `` name`text` `` in runtime code is replaced by what it returns. It gets the text as written and a `Reader *`, and follows the same rules for output and declarations. A name has one reader, and is not also a syntax macro.

```c
[[cccc::comptime(reader("calc"))]]
Token *calc(const char *text, Reader *r) {
    if (!text[0])
        ReaderError(r, 0, "empty expression");
    Token *expr = Tokenize(text);
    return `(${expr})`;
}

int n = calc`6 * 7`;
```

```c
// Inside a comptime function.
TokCursor *c = TokOpen(Tokenize("(a, b) c"));
TokExpectPunct(c, "(");          // now inside the group
Token *inner = TokRest(c);       // a , b
TokExpectPunct(c, ")");          // back out
Token *last = TokExpectIdent(c); // c
```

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
| `RegisterMemberHook(ty, member, hook)` | Answer `x.member` on a type that has no such member |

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

The canonical form used in this document and in CCCC examples is `[[cccc::comptime]]`.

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
  [Pre-parse macro declaration context](macros-execution.md#what-comptime-code-can-see));
  any other initialized global is not.
- Global-generation macros run before the main parse, so generated definitions
  are visible everywhere. Inline macros expand at the call site and follow
  normal C declaration rules for any side-effect definitions they emit.
- `PublishNode(obj)` publishes generated functions and globals in the current
  parser scope. Generated struct/union/enum/typedef types already self-publish,
  and `PublishNode(type)` is accepted as a no-op.
- `void` macros cannot be used in expression position; doing so is a compile
  error.

[^tags]: Limitation: `GetType("struct X")` does not find a struct tag of runtime code there ([#56](https://github.com/takeiteasy/cccc/issues/56)).
