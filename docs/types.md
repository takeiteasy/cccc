# Type compatibility

Two C types are *compatible* when the language treats them as the same type
for a given purpose — assigning through a pointer, selecting a `_Generic`
arm, answering `__builtin_types_compatible_p`. ISO C leaves some of the
details implementation-defined, and where it does, **gcc and clang genuinely
disagree**. This guide covers what CCCC computes, and which of the two
readings it takes.

## The everyday rules

CCCC follows the C notion of compatible types:

- **Top-level `const` / `volatile` / `restrict` are ignored.** `int` and
  `const int` are compatible; `char *` and `char *const` are compatible.
- **Qualifiers below the top level are significant.** `char *` and
  `const char *` are *not* compatible, and neither are `char **` and
  `const char **` — the mismatch is one level down, not at the top.
- **`_Atomic` is significant below the top level.** `_Atomic int *` and
  `int *` are not compatible; nor are `void(_Atomic int)` and `void(int)`.
- **`char`, `signed char` and `unsigned char` are three distinct types.**
  Plain `char` is signed but not compatible with `signed char`, so
  `_Generic` tells them apart and `signed char *p = char_ptr;` warns with
  `-Wpointer-sign`.
- **Arrays** are compatible when their element types are compatible and
  either both lengths are unspecified or the two lengths are equal. `int[3]`
  is compatible with `int[3]` and with `int[]`, but not with `int[4]`.
- **Enumerated types** are compatible with their implementation-defined
  underlying integer type (and vice versa), but two separately declared
  `enum` tags are never compatible with each other even at identical
  width and signedness.

`__builtin_types_compatible_p(t1, t2)` reports exactly this relation and
folds to a `1` / `0` constant at compile time. It parses two `type-name`
operands; spell a function or qualified-return type through a `typedef` if
the inline abstract declarator does not parse.

## Typedef redefinition

A typedef may be repeated in the same scope when every declaration names the
same type, qualifiers included. A conflicting one is an error:

```c
typedef int T;
typedef int T;           // ok
typedef struct S S;
typedef struct S S;      // ok
typedef const int C;
typedef int C;           // error: typedef redefinition with different types: 'C'
enum { K };
typedef int K;           // error: 'K' redeclared as a different kind of symbol
```

When both declarations come from system headers, the conflict is a warning and
the later one wins. A nested scope may give the name any type.

## One meaning per name

A scope gives a name one meaning. A function body's outermost block shares its
parameters' scope.

| In one scope | Example | Result |
|---|---|---|
| Local or parameter repeated | `int a; int a;` | `redefinition of 'a'` |
| Variable, function, typedef or enumerator sharing a name | `int g; int g(void);` | `'g' redeclared as a different kind of symbol` |
| File-scope variable made `static` later | `extern int g; static int g;` | `static declaration of 'g' follows non-static declaration` |
| `static` variable redeclared without `static` or `extern` | `static int g; int g;` | `non-static declaration of 'g' follows static declaration` |
| `static` variable, then `extern` | `static int g; extern int g;` | ok, stays `static` |
| Local, then `extern` | `int a; extern int a;` | `extern declaration of 'a' follows declaration with no linkage` |
| `extern`, function or file-scope declaration repeated | `extern int a; extern int a;` | ok |

A block-scope `extern` or function declaration must also match the kind of the
file's object or function of that name, even when a local hides it. A nested
scope may reuse any name. A [REPL](repl.md) session may redo a file-scope
declaration.

A function takes no `register` or `_Thread_local`, and no `static` on a
block-scope declaration (`invalid storage class for function 'g'`).

## `_Generic` arm selection

The controlling expression undergoes the lvalue conversion first: its own
top-level `const`, `volatile`, `restrict`, **and `_Atomic`** are dropped
before any arm is considered. An arm is then chosen when its type is
compatible with that converted type.

```c
_Atomic int ai = 0;
_Generic(ai, int: 1, _Atomic int: 2, default: 0);   // -> 1
```

`ai`'s `_Atomic` is stripped by the conversion, so it matches the plain
`int:` arm. An `_Atomic int:` arm and a plain `int:` arm may coexist in one
selection — they are distinct, so this is not a "two compatible types"
error — but an unqualified controlling expression can only ever pick the
plain one.

The strip is unconditional, so a non-lvalue controlling expression such as
`(_Atomic int)0` also matches the plain `int:` arm. gcc agrees; clang keeps the
`_Atomic` there and selects `default`.

A top-level-qualified arm (`const int:`) is likewise unreachable from an
unqualified control, for the same reason.

## Unnamed struct members

An untagged `struct { ... };` or `union { ... };` inside another is an
anonymous member. A tagged one (`struct T { ... };`, `struct T;`) or a typedef
name alone adds nothing and warns, unless `-fms-extensions` is given:

```c
struct T { int a; };
struct W { struct T; int x; };  // sizeof is 4; 8 with -fms-extensions, and w.a works
```

With the flag, an incomplete type there is an error. A `typeof(...)` or
`_Atomic(...)` specifier never adds a member.

## Where gcc and clang disagree

CCCC takes one reading wherever the two compilers differ:

| construct | CCCC |
|---|---|
| `__builtin_types_compatible_p(_Atomic int, int)` | `0`: `_Atomic` is significant |
| an array element's `_Atomic` (`_Atomic int[3]` vs `int[3]`) | `0` |
| a function type's own return-type `const`/`volatile` (`volatile int(void)` vs `int(void)`) | `1`: dropped |
| `__builtin_types_compatible_p` on a function parameter's `_Atomic` | significant; its `const` is not |
| `_Alignof((i64)x)` for a typedef `i64` with `aligned(N)` | `N`: a cast keeps the typedef's alignment |
| `_Alignof(x + g)` for `int x` and `typedef int i64 aligned(64)` `g` | `4`, the plain type's alignment (clang); gcc gives `64` or `4` by operand order |
| `long long g __attribute__((aligned(2)));` then `extern long long g;` | the request sticks: `2` (clang); gcc gives `8` |
| `struct T; typedef struct T T4 __attribute__((aligned(4))); struct T { double d; };` | an error (clang lowers `T4`, gcc ignores it) |
| a typedef with two `aligned` (`aligned(16)) __attribute__((aligned(4))`) | the largest request: `16` |
| a `vector_size` vector initialised or assigned from a vector of another element type, or `xmm b = {a}` | an error (gcc); clang accepts both |
| `&a[i]` of a `vector_size` vector `a` | accepted (gcc); clang rejects it |
| assigning `char **` to `const char **` (or back) | an error (gcc); clang warns |
| `int f(...)` before C23 | an error |
| `auto *p = &x;`, `auto a = 1, b = 2;` | accepted, with `-Wauto-declarator` |

The policy is a **parse-time** decision: it feeds folded `sizeof`, member
offsets, and `_Static_assert` constants that the VM and the native backends
must all agree on. Native code contains the answer of
`__builtin_types_compatible_p` as a constant, whichever compiler builds it.
An emit block is copied as written into `--emit=lowered` output, so there the
compiler that reads the output answers.

A function redeclaration must agree with the earlier declaration, otherwise
it is an error (`conflicting types for 'g'`): `int g(int); int g(double);`
fails, as does `int h(); int h(float);` (a `float` parameter changes under
the default argument promotions, so `()` cannot match it before C23).

An object redeclaration must agree the same way, qualifiers included:
`extern int x; extern double x;` and `extern const int y; extern int y;` fail
(`conflicting types for 'x'`). An incomplete array type completes
(`extern int a[]; extern int a[5];`).

`long` and `long long` are distinct types even though both are 64 bits:
`int f(long); int f(long long);` is a conflict, `long *p = &ll;` is an error, and
`_Generic` tells them apart. `LL` and `ULL` literals are `long long`.

Across input files, `struct S` and `union S` with one tag are compatible when
either side is incomplete (an opaque declaration) or their layouts match.

Every declaration of a name in the file must agree, including a block-scope one
whose block has closed: `void k(void) { int q(int); } int q(double);` fails.
A block-scope prototype sets the type only inside its block, so after
`int g(); void f(void) { int g(int, int); }` a call `g(1)` outside `f` is still
an unprototyped call. A block-scope `extern int q;` followed by a file-scope
function `q` is an error (`redeclared as a different kind of symbol`).

`_Generic` arm selection ignores a top-level `_Atomic` on the controlling
expression, as both compilers do.

### `_Atomic` layout

An `_Atomic` object can be larger or more strictly aligned than its plain type.
The layout is that of the platform's system compiler: clang on macOS, gcc on
Linux.

| size of the plain type | macOS | Linux |
|---|---|---|
| 1, 2, 4, 8, 16 | alignment raised to the size | the same |
| 3, 5–7, 9–15 | padded to 4, 8 or 16 bytes and aligned to that | unchanged |
| more than 16 | unchanged | unchanged |

```c
typedef struct { int a, b; } I2;       // size 8, alignment 4
_Static_assert(_Alignof(_Atomic I2) == 8);
```

A native build with the other compiler (`CCCC_NATIVE_CC=gcc` on macOS) stops
with `cccc/host layout disagreement` when the program uses one of the sizes in
the second row.

### Members of an `_Atomic` struct

An `_Atomic` struct or union is read and assigned whole. Accessing one of its
members is an error, as in clang; copy it to a plain one first:

```c
_Atomic I2 l = {5, 6};
l.a = 1;               // error
I2 v = l;              // fine
v.a = 1;
l = v;
```

`sizeof l.a` and `typeof(l.a)` are allowed, since they access nothing.

### Inferred declarations

`auto` (C23) and GNU `__auto_type` infer a variable's type from its
initializer. ISO C leaves a pointer declarator and several declarators in one
declaration undefined, gcc rejects both, and clang accepts them when every
declarator infers the same type. CCCC accepts them on that condition, and `-Wauto-declarator` (part
of `-Wall`) flags the gcc-rejected forms:

| declaration | |
|---|---|
| `auto x = 1;` / `__auto_type x = 1;` | ✓ |
| `auto x __attribute__((unused)) = 1;` | ✓ |
| `auto *p = &x;` / `__auto_type *p = &x;` | warns |
| `auto a = 1, b = 2;` | warns |
| `auto a = 1, b = 2.0;` | error |
| `auto int x = 1;` | ✓, infers nothing: beside a type `auto` is a storage class, for variables in a function |

`-Werror=auto-declarator` turns the warning into an error, for code that must
also build with gcc.

`__auto_type` is a keyword in every `--std`; `auto` inference needs
`--std=c23` or later. Both need an initializer, and declarator attributes
(including `cleanup`) apply to the variable as for any other declaration.
