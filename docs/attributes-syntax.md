# Attribute Syntax

Attribute spellings (`[[...]]`, `@`, `__attribute__`), where attributes may appear, and `asm` labels.

## Spellings

| Kind | Spelling | Examples |
|---|---|---|
| CCCC-specific | `[[cccc::name]]` | `[[cccc::comptime]]`, `[[cccc::test]]`, `[[cccc::test_setup]]` |
| Standard C23 | `[[name]]` | `[[nodiscard]]`, `[[maybe_unused]]` |
| Custom comptime | `[[cccc::name]]` or `[[ns::name]]`, whichever its handler was registered with ([namespaces](macros-attributes.md#namespaces)) | `@serialize`, `@liba::tag` |
| GNU | `__attribute__((name))` | `__attribute__((packed))`, `__attribute__((aligned(16)))` |

```c
[[cccc::comptime]]
Node *make_answer(void) { return MakeIntLiteral(42); }

[[cccc::test(suite = "math")]]
void test_add(void) { AssertEq(1 + 1, 2); }

struct __attribute__((packed)) point { char x; int y; };
```

CCCC-specific attributes also accept `__comptime`, `__comptime__`, `__test`, `__test__`, `__test_setup`, `__test_setup__`, `__test_teardown` and `__test_teardown__`. The plain names stay ordinary identifiers.

Custom comptime attributes run on file-scope declarations (types, typedefs, functions, globals) and on members of structs and unions, including those declared inside a function. Their arguments arrive as expression nodes after the target is built; read them with `StringLiteralValue` and `ConstIntValue` ([macros-attributes.md](macros-attributes.md#custom-attributes), [members](macros-attributes.md#member-attributes)). An unknown `[[cccc::name]]` with no handler is dropped with `-Wunknown-attributes`, on by default ([warnings.md](warnings.md)).

## `@` shorthand

`@name` is a short spelling of `[[...]]`, with the same positions and arguments:

| Written | Means |
|---|---|
| `@x`, `x` a C23 standard attribute (`@nodiscard`) | `[[x]]` |
| `@x` otherwise (`@test`, `@serialize`) | `[[cccc::x]]` |
| `@ns::x` (`@acme::tag`) | `[[ns::x]]` |

```c
@test
void test_add(void) { AssertEq(1 + 1, 2); }

struct @packed point { char x; int y; };
```

Every attribute cccc knows works this way, whichever compiler it comes from: `@packed` is `[[cccc::packed]]`, and the host compiler gets `__attribute__((packed))`. A [custom handler](macros-attributes.md) of the same name comes first. A name nobody knows is an error, so a misspelled mark, or one whose library is not included, is never dropped. `@` is left alone inside literals, comments and backtick text. It cannot mark a directive; use a [`#pragma cccc` block](macros-includes.md).

## Output

`--emit=preprocessed` prints each attribute in its home spelling and drops CCCC-only attributes. Other attributes pass through. `--emit=expanded`, `--emit=lowered` and a native build print only the attributes the output needs, in GNU spelling[^serializer].

| Home | `--emit=preprocessed` prints | Examples |
|---|---|---|
| CCCC | Nothing | `[[cccc::test]]`, `@serialize`; also `@assume(e)`, which some hosts have no spelling for |
| A custom handler in another namespace | `[[ns::name]]` in C23 mode, else nothing | `@liba::tag` |
| Standard C23 | `[[name]]` in C23 mode, else the GNU spelling[^stdgnu] | `[[nodiscard]]` prints `[[nodiscard]]`; with `--std=c17` it prints `__attribute__((warn_unused_result))` |
| GNU | `__attribute__((name))` | `[[gnu::packed]]` prints `__attribute__((packed))`; `@packed struct S` prints `struct __attribute__((packed)) S`, where the host applies it |
| Unknown name in a namespace, or a known name in a namespace it lacks | `[[ns::name]]` as written; nothing under `cccc::` | `[[acme::foo(1)]]`, `[[acme::packed]]` <!-- attr-ns: ok --> |

A list that mixes homes prints one group per spelling, `[[...]]` first.

[^stdgnu]: A standard attribute takes its GNU name when it has one: `nodiscard` (its message is dropped) becomes `warn_unused_result` and `maybe_unused` becomes `unused`. `no_unique_address` has no GNU form and is dropped. `deprecated`, `noreturn`, `fallthrough`, `unsequenced` and `reproducible` keep their names.
[^serializer]: A packed struct is `} __attribute__((packed));` whichever namespace it was written in.

## Where attributes may appear

| Position | GNU | C23 |
|---|---|---|
| Storage class specifiers | yes | yes |
| Before a declarator | yes | yes |
| After a declarator | yes | yes |
| Between the name and its `[` or `(`: `int a [[maybe_unused]] [3];` | no | yes (the entity) |
| Between two dimensions: `int a[2] [[x]] [3];` | no | yes (the array type) |
| Before an abstract declarator | yes | yes |
| Struct or union: before the tag, after the body | yes | yes |
| Enum specifier | yes | yes |
| Labels | yes | yes |
| After a parenthesised declarator | yes (the entity) | yes (the type) |
| Statement level | no | no |

```c
int (*handler)(void) __attribute__((aligned(16)));  // the pointer is aligned
int (*rows)[4] __attribute__((aligned(32)));
```

A C23 attribute after a parenthesised declarator applies to the type before it, as in GCC, so `int (*fp)(void) [[gnu::aligned(16)]]` leaves `fp` unaligned.

A function attribute on a function-pointer declarator applies to the function it points to, so calls through the pointer are checked like direct calls:

```c
void (*log_fn)(const char *, ...) __attribute__((format(printf, 1, 2)));
log_fn("%d", "x");  // -Wformat warning under -Wformat
```

Covered: `format`, `nonnull`, `returns_nonnull`, `sentinel`, `noreturn`, `warn_unused_result`/`nodiscard`, `pure`, `const`, `malloc`, `alloc_size`, `error`, `warning`, in the GNU or `[[gnu::...]]` spelling.

### Name spellings

`[[__gnu__::name]]` equals `[[gnu::name]]`, and any GNU or standard name may be written `__name__`, as headers do:

```c
int buf[4] [[__gnu__::__aligned__(16)]];  // same as [[gnu::aligned(16)]]
[[__nodiscard__]] int parse(void);        // same as [[nodiscard]]
```

### Namespaces

`cccc::` has every attribute in the table below. In `[[ ]]` form the other namespaces have only their own, as in GCC and Clang:

| Attribute | Namespaces | Example |
|---|---|---|
| Standard C23 | none | `[[nodiscard]]`, `[[maybe_unused]]` |
| Standard C23 with a GNU twin (`deprecated`, `noreturn`, `fallthrough`, `unsequenced`, `reproducible`) | none, `gnu::` | `[[deprecated]]`, `[[gnu::deprecated]]` |
| GNU | `gnu::` | `[[gnu::aligned(16)]]` |
| `always_inline`, `noinline` | `gnu::`, `clang::` | `[[clang::noinline]]` |
| `unavailable` | `gnu::` in gcc, `clang::` in clang | `[[gnu::unavailable]]`, `[[clang::unavailable]]` |
| `optimize` | `cccc::`, none, `gnu::` | `[[gnu::optimize("O2")]]` |
| CCCC | `cccc::`, none | `[[cccc::optimize]]`, `[[cccc::comptime]]` |
| OpenCL address spaces (`global`, `local`, `constant`, `private`, `generic`) | `cccc::` | `[[cccc::global]]` |

`__gnu__::` and `__clang__::` equal `gnu::` and `clang::`. `__attribute__((name))` needs no namespace.

A known name in a namespace it lacks is ignored with a `-Wunknown-attributes` warning, on by default, that names its spelling:

<!-- attr-ns: ok -->
```c
[[cold]] void fail(void);
// warning: 'cold' is not a standard attribute; write [[gnu::cold]] [-Wunknown-attributes]
```

A namespaced custom handler takes its namespace and name even where the table lacks it, as `[[acme::cold]]` would. An unknown `cccc::`, `gnu::` or `clang::` name is an error; one in another namespace is ignored with a `-Wattributes` warning. `__has_c_attribute(ns::name)` follows the same table: `__has_c_attribute(gnu::packed)` and `__has_c_attribute(cccc::packed)` are 1, `__has_c_attribute(packed)` is 0. <!-- attr-ns: ok -->

The structural markers `comptime`, `test`, `test_setup`, `test_teardown`, `build` take `cccc::` or no namespace. In any other namespace they are an error: `[[gnu::test]]` reports `'test' is a cccc attribute; write [[cccc::test]]`. <!-- attr-ns: ok -->

## `asm("symbol")` labels

A GNU asm label after a function declarator keeps the C identifier for lookup and uses the label as the external FFI symbol:

```c
typedef int Print(const char *);

Print say asm("puts");

int main(void) {
    Print a asm("puts"), b asm("puts");
    say("file scope");
    a("first");
    b("second");
}
```

A label on a global variable changes nothing in the VM; `--emit=expanded` and a native build keep it, so the host compiler names the symbol by it.
