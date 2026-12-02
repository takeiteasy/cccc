# Parsed but Ignored Attributes

Attributes accepted without effect, and the ones refused.

## Parsed but Ignored

cccc ignores only the attributes it knows are safe to ignore. An unknown vendor attribute could change a type's size, alignment or representation, so it is an error that no warning flag turns off.

| Attribute | Example | Result |
|-----------|---------|--------|
| Recognized by `__has_attribute` | `__attribute__((cold))`, `[[gnu::noinline]]` | Accepted silently |
| Known, but `__has_attribute` is 0 | `nothrow`, `no_sanitize`, `no_sanitize_address`, `no_address_safety_analysis`, `availability`, `format_arg` | Ignored with a `-Wattributes` warning |
| Unknown vendor name | `__attribute__((bogus))`, `[[gnu::bogus]]`, `[[clang::bogus]]` | Error: `'bogus' is not supported` |
| Unknown unscoped or other namespace | `[[bogus]]`, `[[foo::bogus]]` | `-Wattributes` warning, as C23 requires |
| Known name in a namespace it lacks | `[[cold]]`, `[[cccc::cold]]` | `-Wunknown-attributes` warning (on by default) naming its spelling ([namespaces](attributes-syntax.md#namespaces)) <!-- attr-ns: ok --> |

A header that checks `__has_attribute(cold)` before using it compiles cleanly under `-Wall -Werror`.

Ignored attributes include (but are not limited to):

| Attribute | Syntax | Tracking |
|-----------|--------|----------|
| `no_unique_address` | C23 | Parsed but ignored — VM optimisation deferred |
| `visibility` | GNU | Recognized by `__has_attribute` (no ELF, so no-op) |
| `section` | GNU | Recognized by `__has_attribute` (no object-file sections) |
| `weak` | GNU | Silently ignored: a weak symbol links as a strong one, so an undefined weak function or variable is an error rather than a null address, and a strong definition elsewhere does not override a weak one. Tracked by [#2139](https://todo.sr.ht/~takeiteasy/cccc/2139) |
| `alias` | GNU | Recognized by `__has_attribute` (no linker) |
| `target` | GNU | Recognized by `__has_attribute` (no per-function ISA codegen) |
| `hot` / `cold` | GNU | Recognized by `__has_attribute` (no branch-temperature layout) |
| `always_inline` / `flatten` / `noinline` | GNU | Recognized by `__has_attribute` (no inliner in the JIT); `always_inline` and `noinline` also take `[[clang::...]]` |
| `gnu_inline` | GNU | On an `extern inline` definition: inline-only, compiled only when called. A later non-inline definition in the same file, or a real definition in another file, takes precedence. `-c=native` gives a called one a weak out-of-line copy |
| `used` | GNU | Recognized by `__has_attribute` (no symbol-level DCE) |

`vector_size`, `mode`, `may_alias`, `transparent_union` and other layout-changing attributes are unknown vendor names, so they are errors. `__has_attribute` is 0 for them, so a header that tests first takes its fallback.
