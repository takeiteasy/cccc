# Custom Attribute Handlers

Comptime functions that run when a declaration carries a user-defined attribute.

## Custom Attributes

A comptime function registers a declaration attribute:

```c
[[cccc::comptime(attribute("serialize"))]]
void define_serializer(AttrTarget *target) {
    Type *ty = $ATTR_TARGET_TYPE(target);
    const char *name = AttrTargetName(target);

    Obj *fn = MakeFunction("serialize_Point", GetType("int"));
    FnAddParam(fn, "p", MakePointer(ty));
    WithFn(fn) {
        FnSetBody(fn, Quote("return sizeof(struct Point);"));
    }
    PublishNode(fn);
}

@serialize
struct Point { int x; int y; };
```

### Namespaces

`attribute("name")` defines `[[cccc::name]]`, written `@name`.
`attribute("ns", "name")` defines `[[ns::name]]`, written `@ns::name`, so two
libraries can each have a `tag`:

```c
[[cccc::comptime(attribute("liba", "tag"))]] void a_tag(AttrTarget *t) { ... }
[[cccc::comptime(attribute("libb", "tag"))]] void b_tag(AttrTarget *t) { ... }

@liba::tag
int x;
@libb::tag
int y;
```

One function may handle several attributes of the same shape:

```c
[[cccc::comptime(attribute("column"), attribute("db", "column"))]]
void column(AttrTarget *t, Node *name) {
    if (!strcmp(AttrTargetNamespace(t), "db"))
        ...
}
```

A handler is reached only through its namespace: `[[name]]` and
`__attribute__((name))` name built-in attributes. These definitions are errors:

| Definition | Why |
|---|---|
| `attribute("gnu", ...)`, `attribute("clang", ...)`, `attribute("", ...)` | The namespace is reserved |
| `attribute("operator")`, `attribute("test")` and other built-in `cccc` names | The name is taken |
| `attribute("deprecated")` and other C23 standard names | `@deprecated` means `[[deprecated]]` |
| A second function for the same namespace and name | One handler per attribute |

The handler's first parameter is always `AttrTarget *`. Fixed parameters
after that receive attribute arguments as `Node *` expression nodes. A handler
of another shape is a compile error at its definition, used or not.
`@answer(123)` calls a handler shaped like:

```c
[[cccc::comptime(attribute("answer"))]]
void answer_attr(AttrTarget *target, Node *value) { ... }
```

A handler reads a string argument with `StringLiteralValue(node)` and an
integer argument with `ConstIntValue(node, &out)`, which accepts any integer
constant expression (`3`, `-1`, `N * 2`, an enum constant) and returns false for
anything else:

```c
[[cccc::comptime(attribute("weight"))]]
void weight_attr(AttrTarget *target, Node *value) {
    int64_t w;
    if (!ConstIntValue(value, &w))
        MacroErrorAt(value, "@weight expects an integer constant");
}
```

Variadic attribute handlers use the same `$ast_vararg_*` helpers as inline
macros. The target helpers are:

| Helper | Description |
|---|---|
| `AttrTargetKind(target)` | `ATTR_TARGET_TYPE`, `ATTR_TARGET_FUNCTION`, `ATTR_TARGET_GLOBAL`, `ATTR_TARGET_TYPEDEF`, `ATTR_TARGET_MEMBER`, `ATTR_TARGET_PARAM`, `ATTR_TARGET_LOCAL`, `ATTR_TARGET_RETURN` or `ATTR_TARGET_TYPE_NAME` |
| `AttrTargetName(target)` | Source name when available |
| `AttrTargetNamespace(target)` | Namespace of the attribute that reached the handler, `"cccc"` for `@name` |
| `AttrTargetSpelling(target)` | Its name without the namespace, as `"column"` for `@db::column` |
| `$ATTR_TARGET_TYPE(target)` | Target type (the member's or parameter's type for those targets) |
| `AttrTargetObj(target)` | Function/global object, or `NULL` for type/typedef/member/parameter targets |
| `AttrTargetToken(target)` | Source token for diagnostics, as a one-token list |
| `AttrTargetMember(target)` | The `Member *` of a member target, else `NULL` |
| `AttrTargetOwner(target)` | The struct/union declaring a member target, or the function type of a parameter target, else `NULL` |
| `AttrTargetParam(target)` | The parameter's `Type *` of a parameter target, else `NULL` |
| `AttrTargetParamIndex(target)` | Position of a parameter target in its parameter list, else `-1` |

### Bare words

`words("unknown", ...)` lets an attribute take one of those identifiers as its
only argument, without it naming anything. The handler receives it as a string:

```c
[[cccc::comptime(attribute("bounds"), words("unknown"))]]
void bounds(AttrTarget *t, Node *first, ...) {
    // @bounds(unknown): StringLiteralValue(first) is "unknown"
}
```

### Arguments as tokens

`tokens` leaves the arguments unparsed, so they can be types or names that mean
nothing in C. The handler takes only the target and reads them with the
[token APIs](macros-api.md#token-apis):

```c
[[cccc::comptime(attribute("tagged"), tokens)]]
void tagged(AttrTarget *t) {                          // @tagged(Vec2, len)
    TokCursor *c = TokOpen(AttrTargetTokens(t));
    Type *type = TokExpectType(c);
    TokExpectPunct(c, ",");
    const char *name = TokText(TokExpectIdent(c));
}
```

`AttrTargetTokens` is `NULL` when there are no arguments. Two declarations have
the same arguments when they are spelled the same.

### Before the body

A handler on a function runs after its body. With `before_body` it runs once the
function's parameters are known, so what it registers applies inside the body:
`attribute("method"), tokens, before_body`. It cannot see the body.

## Functions in a struct

One comptime function can take over the functions written in struct and union
bodies, which are an error otherwise. [Methods](methods.md) are such a handler.

```c
[[cccc::comptime(struct_functions)]]
TokenSeq *functions(Type *owner, Token *type, TokenSeq *functions) { ... }
```

| Parameter | Holds |
|---|---|
| `owner` | The struct or union, complete |
| `type` | Its name as written in C: `Vec2`, `struct S` |
| `functions` | One `TokenSeq *` per function: what comes before the name, the name (`operator` and the symbol for `operator+(...)`), the parameters and what follows them, and the body, `NULL` for a prototype |

It runs after the declaration that holds the struct and returns a `TokenSeq *` of
two entries: declarations and definitions. Both are parsed there at file scope.
With nested structs, the declarations of all of them come before the first
definition.

A mark that the handler copies to both runs its own handler once: after the body,
or on the declaration for a `before_body` handler. For a function without a body
it runs on the declaration. `FnHasAttr` finds the mark from the declaration on.

## Where attributes can go

| Position | Target | Handler runs |
|---|---|---|
| Function, global, typedef, tag | as named | after the declaration |
| Local variable | `LOCAL` | after the enclosing function |
| Return value, after the `*` (`int * @x f(void)`) | `RETURN`; `AttrTargetType` is the pointer | after the declaration |
| Member, parameter | `MEMBER`, `PARAM` | after the declaration; after the enclosing function for a local struct |
| Type name, after the `*`: a cast `(int * @x)p`, `sizeof`, `_Generic`, `typeof`, a compound literal | `TYPE_NAME`; `AttrTargetType` is the pointer and there is no name | after the enclosing function or declaration |
| Array type name, block literal's return type, statement | none: a compile error | |

On a pointer or array variable, a pointer return value, or a pointer or array typedef, the attribute stays on the type, where `ParamHasAttr` and the other `ParamAttr*` helpers read it. `typeof` of an expression, `auto` and `__auto_type` do not copy it. Declarations that repeat an attribute on an object, return value or parameter must give it the same arguments. On the pointers of an array of pointers (`int * @attr a[2]`) the handler runs with the element's pointer type as the target type, and on an array behind a pointer (`int (*r)[4] @attr`) with the array type.

## Arguments that name other declarations

Arguments written after a `*` or after the declarator can name declarations that come later or the object itself: any parameter, any member of the same struct, or the variable being declared.

```c
void copy(char *dst @len(n), const char *src @len(n), int n);
struct S { char *data @len(used); int used; };
int *p @span(p, p + 4) = buffer;
```

An anonymous `struct` or `union` member and what is around it count as one struct: each can name the members of the other. A named inner struct cannot name the members around it.

A handler or pass tells these names apart from ordinary variables:

| Helper | Returns |
|---|---|
| `NodeParamIndex(node)` | the parameter's position when the node names one, else `-1` |
| `NodeSiblingName(node)` | the member's name when the node names one, else `NULL` |

An attribute written after the tag or the closing brace of a `struct`, `union`
or `enum` that is defined together with variables
(`struct S { ... } @attr g;`) runs once as an `ATTR_TARGET_TYPE` target. A
leading attribute (`@attr struct S { ... } g;`) targets the variables as
`ATTR_TARGET_GLOBAL`.

An attribute on a typedef (`typedef struct { ... } T @attr;`) runs once as an
`ATTR_TARGET_TYPEDEF` target. Variables declared with `T` do not run it again.

## Member attributes

A custom attribute can sit on a struct or union member, in any declarator
position:

```c
struct Account {
    int id @column("account_id");   // after the declarator
    @column("tag") int a, b;        // before the type: a and b both carry it
    int flags : 3 @column("flags"); // after a bit-field width
};
```

A handler registered for the name runs once per attributed member, after the
enclosing declaration is complete, so offsets are final and the owner's member
list is full. `a` and `b` each get their own run of the handler. An anonymous
struct/union member takes attributes from the declaration specifiers only.

A struct-level handler reads the attributes while it walks the members:

```c
[[cccc::comptime(attribute("columns"))]] void columns(AttrTarget *target) {
    Type *ty = AttrTargetType(target);
    for (int i = 0; i < StructMemberCount(ty); i++) {
        Member *m = StructMemberAt(ty, i);
        if (MemberHasAttr(m, "column"))
            use(StringLiteralValue(MemberAttrArg(m, "column", 0)));
    }
}
```

| Helper | Description |
|---|---|
| `MemberHasAttr(m, "name")` | 1 if the member carries the attribute |
| `MemberAttrArgCount(m, "name")` | Argument count of the first use, `-1` if absent |
| `MemberAttrArg(m, "name", i)` | Argument `i` of the first use as a `Node *`, or `NULL` |
| `MemberDefault(m)` | The [default](constructors.md#default-values) as an object of the member's type, evaluated where it is used, or `NULL`. Call it inside `WithFn` |
| `MemberAttrCount(m)` | Number of attribute uses on the member |
| `MemberAttrNameAt(m, i)` | Name of use `i`, or `NULL` |
| `MemberAttrArgCountAt(m, i)` | Argument count of use `i`, `-1` if out of range |
| `MemberAttrArgAt(m, i, j)` | Argument `j` of use `i`, or `NULL` |

The name-based helpers see the first use when a name repeats; the `At` helpers
walk every use. A name is the attribute's own name in `cccc` and `"ns::name"`
elsewhere. A member attribute needs a registered handler: a use with none is
not recorded. A member handler that has nothing to do can be an empty
function.

On the members of a struct declared inside a function, handlers run after the
enclosing function, as they do for its locals. Handlers do not run on
declarations in comptime code.

## Function attributes

The arguments of an attribute on a function can name its parameters. It goes before the function or after its parameter list:

```c
@points(to) struct view make(int *from, int *to);
struct view make(int *from, int *to) @points(to);
```

| Helper | Description |
|---|---|
| `FnHasAttr(fn, "name")` | 1 if a declaration of the function carries the attribute |
| `FnAttrArgCount(fn, "name")` | Argument count of the first use, `-1` if absent |
| `FnAttrArg(fn, "name", i)` | Argument `i` of the first use as a `Node *`, or `NULL`. `NodeParamIndex` says which parameter it names |

`fn` is the function's `Obj *`. An attribute after the `*` of a pointer result is on the result instead: read it with `ParamHasAttr(TypeReturnType(ty), "name")`.

When one declaration declares several functions, an attribute before them applies to all of them, and its arguments cannot name parameters.

## Parameter attributes

A custom attribute can sit on a parameter of a function or a function type,
before the type or after the declarator:

```c
int area(int w @fallback(80), @weight("2") int h);
void (*shade)(int w @fallback(80));
```

A handler registered for the name runs once per attributed parameter with an
`ATTR_TARGET_PARAM` target, after the declaration is complete. A function-level
handler reads the attributes by walking the function type:

```c
[[cccc::comptime(attribute("describe"))]] void describe(AttrTarget *target) {
    Type *fn = AttrTargetType(target);
    for (int i = 0; i < TypeParamCount(fn); i++)
        if (ParamHasAttr(TypeParamAt(fn, i), "weight"))
            use(StringLiteralValue(ParamAttrArg(TypeParamAt(fn, i), "weight", 0)));
}
```

| Helper | Description |
|---|---|
| `ParamHasAttr(p, "name")` | 1 if the parameter carries the attribute |
| `ParamAttrArgCount(p, "name")` | Argument count of the first use, `-1` if absent |
| `ParamAttrArg(p, "name", i)` | Argument `i` of the first use as a `Node *`, or `NULL` |
| `ParamArrayBound(p)` | The length the parameter's `[]` gave (`int a[10]`, `int a[n]`) as a `Node *`, or `NULL`. It names parameters as an argument does |
| `ParamAttrCount(p)` | Number of attribute uses on the parameter |
| `ParamAttrNameAt(p, i)` | Name of use `i`, or `NULL` |
| `ParamAttrArgCountAt(p, i)` | Argument count of use `i`, `-1` if out of range |
| `ParamAttrArgAt(p, i, j)` | Argument `j` of use `i`, or `NULL` |

`p` is the `Type *` from `TypeParamAt(fn, i)`.

Later declarations of the function, including the definition, inherit a
parameter's attributes. One that repeats an attribute must give it the same
arguments, and its handler does not run again. A later declaration may add an
attribute to a parameter that has none.

`ParamAttrArg` on an `@fallback` that names an earlier parameter returns a node
that reads that parameter; use it to inspect the default, not to splice it into
a body.

On a function type (a pointer, typedef, member, parameter or cast) the handler's
`AttrTargetOwner` is that function type, and `AttrTargetObj` is `NULL`. For a
declaration inside a function, handlers run after the function.

An argument can name globals and the parameters of its own list, not a local or
a parameter of an enclosing list. Nested functions, block literals and block
types take parameter attributes too; for a block type, `AttrTargetOwner` is the
function type with the block's parameters.
