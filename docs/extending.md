# Extending cccc

Contributor notes: what a new thing needs besides its code. Most of these are rows in a
table, and a test or the build fails until the row is there.

| New | Needs |
|---|---|
| [Bundled C header](#headers) | A row in `src/core/std_table.c` |
| [Comptime header or library](#headers) | A row in `src/cccc/std_headers.c`, the API docs lists |
| [Attribute](#attributes) | A row in `src/core/attr_registry.c` |
| [Pragma](#attributes) | A row in `BUILTIN_PRAGMAS` in `src/core/preprocess.c` |
| [`__builtin_*` function](#builtins) | A row in `src/core/builtin_registry.c` |
| [Comptime builtin](comptime-builtins.md) | A prototype and a `CC_BUILTIN` line |
| [libc function in the VM](#libc-functions) | A class in `src/cccc/comptime_policy.c` |
| [Host variable in the VM](#libc-functions) | The same, and a row in `HOST_DATA` |
| [Command-line option](#options) | A class in `src/cccc/config.c` |
| [Shim for native builds](architecture.md#shims-for-native-builds) | A row in `SHIMS` in `src/core/shims.h` |
| [Guide](../CONTRIBUTING.md#documentation) | A row in `docs/README.md` |

## Headers

A header under `include/` is embedded in the binary by its row in `src/core/std_table.c`.

The headers under `include/cccc/` have their rows in `src/cccc/std_headers.c`, under their
`cccc/...` name. The table holds 64; `MAX_PRIVATE_HEADERS` raises that. A file on disk is
used before the embedded one.

| Kind | Example | Rules |
|---|---|---|
| Comptime API | `reflection.h`, `testing.h` | A bare `#pragma cccc comptime` inside `#ifdef __CCCC__` after the include guard, which keeps the text out of the program |
| Library | `methods.h`, `derive/json.h` | Registered with `cc_register_library_header`, and read like a user's header |

A library defines handlers, passes or operators of its own:

- Run-time helpers are weak functions in an emit block. C headers they need are included
  above the `#pragma cccc comptime` line, and a native build includes them too.
- A library in several files includes each part outside any comptime section, or its
  functions are not visible.

A public header is also in the `Doxyfile`'s `INPUT` and in
`docs/doxygen/mainpage.dox`. `tools/doclinks.py` checks that, and has the list of internal
ones that are exempt.

## Attributes

A row in `src/core/attr_registry.c` gives the category, the value of `__has_c_attribute`,
the namespaces, how it is printed, and what handles it. The parser, the preprocessor and
the feature tests read this table.

- `CCCC_ROW`, `STD_ROW` and `GNU_ROW` cover the usual cases.
- The handler is an `attr_*` function in `src/core/parse_types.c`, declared in
  `src/core/lang.h`.
- `attr_opaque` is for an attribute the VM ignores and the host compiler acts on. It is
  printed in the lowered C.
- A row without a handler is silently ignored. Add one only where that is safe.
- `cccc::name` and `@name` work for every row. Unknown names in `cccc::`, `gnu::` and
  `clang::` are errors.
- User handlers are matched before the table. The handler of a `pragma(...)` cannot take
  the name of a built-in pragma.

## Builtins

`__builtin_*`, `__atomic_*`, `__sync_*` and `__c11_atomic_*` names the parser accepts have a
row in `src/core/builtin_registry.c`, sorted by name, which `__has_builtin` reads.
`tests/host/test_builtin_list.c` compares the two. The math functions have a table of their
own in `src/core/parse_decl.c`.

## libc functions

Comptime code may call a libc function only if it is in a capability class in
`src/cccc/comptime_policy.c`. A host variable bound with `cc_register_cdata`, such as
`environ`, needs a class there and a view in `HOST_DATA` in `src/cccc/comptime_args.c`.
`tests/host/test_comptime_policy.c` checks both.

## Options

Each option has a class in `src/cccc/config.c`: free, trust or command line only. One that
widens what runs, or where cccc writes, is trust class. `tests/host/test_config.c` checks
that every option has one. An option in the style of `cc` also needs a row in the tables
of [`tools/cccc-cc`](cc-driver.md).
