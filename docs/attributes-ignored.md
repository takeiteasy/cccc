# Parsed but Ignored Attributes

Attributes the VM does not act on, and the ones refused.

## Parsed but Ignored

cccc ignores only the attributes it knows are safe to ignore. An unknown vendor attribute could change a type's size, alignment or representation, so it is an error that no warning flag turns off.

| Attribute | Example | Result |
|-----------|---------|--------|
| Recognized by `__has_attribute` | `__attribute__((cold))`, `[[gnu::noinline]]` | Accepted silently |
| Known, but `__has_attribute` is 0 | `nothrow`, `no_sanitize`, `no_sanitize_address`, `no_address_safety_analysis`, `availability`, `format_arg` | Ignored with a `-Wattributes` warning |
| Unknown vendor name | `__attribute__((bogus))`, `[[gnu::bogus]]`, `[[clang::bogus]]` | Error: `'bogus' is not supported` |
| Unknown cccc name | `@bogus`, `[[cccc::bogus]]` | Error: `unknown attribute 'bogus'` |
| Unknown unscoped or other namespace | `[[bogus]]`, `[[foo::bogus]]` | `-Wattributes` warning, as C23 requires |
| `aligned` after a function declarator's suffix | `int (*fp)(void) [[gnu::aligned(16)]];` | Ignored with a `-Wattributes` warning; it applies to the type, not the pointer |
| Known name in a namespace it lacks | `[[cold]]`, `[[clang::cold]]` | `-Wunknown-attributes` warning (on by default) naming its spelling ([namespaces](attributes-syntax.md#namespaces)) <!-- attr-ns: ok --> |

A header that checks `__has_attribute(cold)` before using it compiles cleanly under `-Wall -Werror`.

## Passed to the host compiler

The VM does nothing with these. `--emit=expanded` and a native build print them on the declaration as written, so the host compiler acts on them, and rejects what it cannot do (Apple clang wants `section("segment,section")`, and errors on `hot` with `cold`).

| Attribute | In the VM |
|-----------|-----------|
| `visibility`, `section` | No object file |
| `target` | No per-function instruction sets |
| `hot` / `cold` | No branch-temperature layout |
| `always_inline` / `flatten` / `noinline` | No inliner; `always_inline` and `noinline` also take `[[clang::...]]` |
| `used` | No symbol-level dead-code removal |
| `__declspec(...)` | Not read. The host compiler needs `-fdeclspec` or `-fms-extensions` |

## Away from a declared symbol

These attributes, `weak` and `alias` describe a function or variable. Written anywhere else they are dropped with a `-Wattributes` warning, as gcc and clang do:

| Position | Example |
|---|---|
| Typedef | `typedef int T __attribute__((used));` |
| Struct or union | `struct __attribute__((visibility("hidden"))) S` |
| Member | `int a __attribute__((used));` |
| After `*` | `int *__attribute__((used)) p;` |

`__declspec` is the exception on a struct or union: written after the keyword (`struct __declspec(align(16)) S`), it is printed there in lowered C. The VM does not read it, so a `__declspec` that changes layout makes the host's layout check fail.

## `weak` and `alias`

Both are resolved by cccc when it links the inputs.

| Case | Result |
|------|--------|
| A `weak` definition and a strong one | The strong one is used |
| Two `weak` definitions | The first is used |
| A `weak` symbol nothing defines | Its address is null; calling it is a null-pointer call. The host libraries are searched first |
| `alias("name")` | Every use of the alias is a use of `name`, which must be defined in the program with a compatible type |

Native output keeps `weak`. Uses of an alias are printed as uses of its target and the alias itself is not emitted, so objects linked outside cccc do not see it. Apple's linker rejects an undefined weak symbol unless it is `weak_import`.

## Ignored

| Attribute | Example | Result |
|-----------|---------|--------|
| `no_unique_address` | C23 | VM optimisation not done |
| `gnu_inline` | GNU | On an `extern inline` definition: inline-only, compiled only when called. A later non-inline definition in the same file, or a real definition in another file, takes precedence. A native build gives a called one a weak out-of-line copy, or its file a private copy when the C library has a function of that name |

Other layout-changing attributes cccc does not model are unknown vendor names, so they are errors. `__has_attribute` is 0 for them, so a header that tests first takes its fallback. [`mode`, `vector_size`, `may_alias` and `transparent_union`](attributes-layout.md) are modelled.
