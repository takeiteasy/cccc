# Comptime Implementation Notes

Contributor notes behind the [macros](macros.md) guides.

## Visibility of globals

Types and prototypes are indexed from any non-system file and resolve on demand. Objects are real storage: the comptime program's data segment is allocated once, right after its own declarations are parsed. An object resolved later, for example from a `GetType`/`VarRef` call at comptime execution time, would have no slot to read or write, so initialized globals resolve only from the main file with a self-contained constant initializer (literals, punctuators, `sizeof`, casts; no identifiers).

Reading a visible global from comptime source splices a *copy* into the comptime program. `Quote` and `MakeVarRef` never bind generated code to that copy.

Code built by a function called at file scope runs in the runtime unit, before it is parsed. A variable it names is declared there as an `extern` (`comptime_index_splice`), and `main.c` links the generated definitions as a program of their own so that the linker ties each such `extern` to the definition. In expression position a template resolves the runtime unit's own objects, and a name the comptime program copied is rejected.

## Declaration tags

A declaration registers under the `struct|union|enum` tag in its own top-level specifiers. A tag inside a function declarator's parameter list is a reference, not a registration: `typedef int (*fp)(struct S *);` registers `fp`, not `S`.

## Demand-driven forwarding

A function definition is indexed by signature. When comptime code calls it, the body is forwarded into the comptime program, and bodies it calls are forwarded transitively. Forwarding is attempted only on demand, so a body that cannot compile in the isolated context is never tried for functions comptime code never references. Typedefs and struct/union/enum definitions inside a comptime block pass through to the main token stream unchanged.

Comptime errors collected during the compile abort it with diagnostics rather than executing a partial program.

## Parse sites

The parser reaches comptime only through `src/core/parse_site.c`. Each entry
there builds a `ParseSite` (kind, token, node, arguments) and passes it to the
handler in `vm->compiler.parse_site`, which `cc_init` takes from
`cc_parse_site_default`. `src/cccc/macros.c` installs its handler at startup,
so every VM that links the comptime engine has one; a core built without it
reports an internal error at a site that needs comptime and treats a name
resolution as a miss.

| Site | Raised for |
|---|---|
| `SITE_CONST_EXPR` | A constant expression that contains a macro call (array length, `case`, enumerator, `_Static_assert`) |
| `SITE_EAGER_EXPAND` | A global initializer deferred until the macro program exists |
| `SITE_ATTR` | A custom attribute handler on a declaration |
| `SITE_RESOLVE_TYPENAME`, `_TAG`, `_VAR` | An undeclared name that the demand-driven index can splice in |
| `SITE_MEMBER_CALL` | `recv.f(args)` or `recv->f(args)` where `f` is no member and a hook is registered |
| `SITE_NOTE_SIGNATURE` | A `__builtin_*` prototype of `reflection.h`, whose handle and pointer parameters the engine reads |
| `SITE_NOTE_HANDLE` | A `Type` or `Obj` that `__cccc_reflect(name)` handed to comptime |

## VM hooks

While comptime code runs, the VM asks the engine through `ComptimeVmHooks`
(`src/core/compiler_types.h`). `cc_init` copies the table from `cc_comptime_hooks_default`, which
`src/cccc/comptime_args.c` fills at startup; a core built without it has no
comptime. Every call sits behind the `comptime_depth` guard.

| Hook | Called for |
|---|---|
| `registry_init`, `registry_free` | `cc_init` and `cc_destroy`: the handle and host-pointer maps |
| `host_range_left` | A load or store that misses every VM segment |
| `host_ptr_take`, `host_ptr_add` | `free` and `realloc` of a host pointer |
| `host_data` | A host data object (`stdout`) loaded at comptime |
| `enforce` | A native call, `dlopen`, `dlsym` or host data load: the [capability classes](comptime-policy.md) |
| `is_builtin` | A call of the comptime API, which skips the `--ffi-*` flags |
| `ffi_check`, `ffi_result` | Before and after a native call: pointer argument checks, handle checks, result copies |

The engine enters the VM through `cc_run_comptime` (`src/core/vm.c`): it runs a
function at an address nested in whatever the VM is doing, loads the arguments
through a callback, and restores the VM's registers, stack and current function
afterwards.

`tests/smoke/core_seam.sh` fails when a core object references a symbol that a
`src/cccc/` file defines.

### Member-call hooks

A hook is a `[[cccc::comptime]]` function `Node *hook(Node *recv, ...)`. The
parser parses the call's arguments, and `recv` is the receiver as an lvalue
(`*p` for `p->f()`). Its fixed parameters must all be `Node *`; another type is
a compile error at the `RegisterMemberHook` call. The hook returns an expression; it is typed in place, so
`v.f() * 2.0f` has the hook's result type. A hook reads its arguments with
`VarargAt` and builds the call with `MakeFuncCall`, which checks it like a
written call.

`RegisterMemberHook(Type *ty, const char *member, Obj *hook)`
registers one. A qualified copy of the type finds the same hook. A real member
always wins, two registrations for one name on a type are an error, and hooks
do not run while the parser is only probing a type. The attribute handler of a
struct is the place to register, because it receives the parsed `Type *`.
The `auto` global probe parses its initializer twice, so a hook must not have
side effects.

### Methods

`RegisterMethod` puts a runtime function in the same table (`MemberHook.is_method`).
`member_hook_call` then builds the receiver and goes through `funcall`, so the
call is checked and typed like a written one, also while the parser is only
probing a type. `is_typename_ex` answers no for `T.` and `struct S.` once the
table has an entry, and `type_method_call` resolves the type itself.

`struct_members` queues the functions of a struct body as `StructFn` records on
`Compiler.pending_structs`. `run_struct_functions` hands them to the
`struct_functions` handler after the file-scope declaration and parses its
output. The file is marked cccc-only, so a native build does not replay its
`#include`. The comptime copy of a struct skips its functions.

## Typed passes

`run_passes` (`src/cccc/macros.c`) runs at the end of `cc_expand_macros`, after
every comptime call is expanded and before `main.c` writes `--emit=expanded` or
`--emit=lowered` output or compiles. The registry is `Compiler.passes`, one list
per kind, appended by `RegisterPass`; registration order is the run
order, and the driver API's `UnitAddPassSource` appends to the same lists.

For each function with a body, `run_function_passes` points `current_fn` and
`compiler.locals` at the function, so locals a pass creates join the function's
frame, and calls each pass with the `Obj *`. A returned body goes through
`cc_install_function_body`, which `FnSetBody` shares: it wraps the body
in a block if needed, types it and binds spliced labels. `mark_addr_escapes`
then re-marks locals whose address escapes, which the tail-call check reads.
Liveness (`mark_live`) is not repeated; a pass that first calls a static
function still links.

In a live session `cc_session_expand_macros` runs the function passes over the
bodies the unit supplies: the `Obj`s prepended since the last one, and an
earlier prototype's `Obj` that a definition filled in (`Obj.passes_ran` is
clear). The REPL builds an expression's wrapper function before the comptime
code is discarded, so passes run on it too.

The walk covers the functions present when it starts. Functions that function
passes generate are adopted afterwards, and so are those the unit passes
generate, so none of them is passed over. The loop that rebuilds the comptime
program's own functions does not run passes.
