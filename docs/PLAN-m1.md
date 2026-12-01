# m1: extension points

**Status: not started; collecting deferrals from m0.** Part of [PLAN.md](PLAN.md). m1 adds the seams the m2+ libraries are built on and makes the core its own library target.

## Done when

- Every row of [Items](#items) is in place.
- The core builds as its own library target and an include-direction check keeps `src/core/` from including `src/cccc/`.
- Test mode and the build tool run as comptime libraries; the `--build` scaffolding is gone.
- The suites run on the comptime test library.

## Items

| Item | Notes |
|---|---|
| Shared call checker | Parsed and built code checked by one function (P1a of `docs/PLAN-hooks.md` at `bf1220f1`) |
| Typed passes | Rewrite a typed function body or the whole unit after checking |
| Parse-site hooks | The parser calls comptime for a construct it cannot resolve (`docs/PLAN-hooks.md` at `bf1220f1`) |
| Syntax macros and readers | Tokens in, tokens out; raw text in. `examples/ccccl/` (cut in m0) returns as the first reader test |
| Operator definitions | Infix and prefix, with a precedence; `^^` and `<=>` are the first users (`^^name` is `__cccc_reflect(name)` until then) |
| Namespaced attribute definitions | Handlers keyed by namespace and name, `[[cccc::comptime(attribute("ns", "name"))]]` for `[[ns::name]]`, so libraries cannot collide with each other or with built-ins; a handler that names no namespace is `cccc`; today's lookup (`find_attribute_macro`) matches the bare name only |
| Pragma definitions | `[[cccc::comptime(pragma("ns", "name"))]]` handlers for line pragmas and `begin`/`end` blocks, defined before use; `_Pragma` works through them |
| Driver API | `CompileFile`, `AddPass`, `RunVM`, `RunNative`, `Spawn` |
| CLI for libraries | Subcommands own their argv (`cccc test`, `cccc build`); add-ons load with `--use=lib` and read `-X key=value`. Project commands in `.cccc.toml` are trust class |
| Comptime API redesign | Around passes and hooks |
| Test mode and build as libraries | Test mode as an `after_unit` pass; `--build` scaffolding removed once `cccc build` runs `build.c` |
| Test suite rewrite | The suites rewritten on the comptime test library |
| Threading rework | The VM's thread support rebuilt around the C11 `<threads.h>` model |
| Core/cccc boundary | Core library target and include-direction check, starting from the [seam inventory](#seam-inventory) |
| Header rewrite | Fresh C23 set matching each host's ABI |
| Attribute pass-through | Opaque slots for unknown attributes, `__declspec`, asm labels, pragmas |

## Deferred from m0

m0 only deletes. Gaps found while cutting are recorded here instead of being filled.

| Gap | Notes |
|---|---|
| C23 `[[unsequenced]]` and `[[reproducible]]` | Missing from `attr_registry.c`; `__has_c_attribute` reports 0 for both |
| `@name` and backtick templates | Gone in m0, with `^^name` (now `__cccc_reflect(name)`). `@name` returns as a syntax macro or reader; backtick quasi-quotes as a reader over `Quote()` |
| Directive routes | Gone in m0 (`@comptime`, `@shared`, `@emit`, `@build`, `@test` on directives, `@define` and friends). Comptime-only and shared includes, emitted directives and mode gates use `#pragma cccc` blocks and the mode macros; a comptime block's `#define` is now an ordinary file-scope macro |
| System headers in comptime | `--comptime-include-all` is gone; a system header reaches comptime only through a `comptime` or `shared` block |
| `mode`, `transparent_union`, `may_alias` | Errors in m0 (`attr_unsupported`); model each, or keep it an error. `[[gnu::may_alias]]` matters for type-punning libraries |
| Inert GNU attributes | `visibility`, `section`, `weak`, `alias`, `target`, `always_inline`, `noinline`, `flatten`, `cold`, `hot`, `used` are recognized and ignored (no apply handler), not implemented as PLAN-m0's "What stays" implies. Decide per attribute in the attribute pass-through item |
| gcc/clang disagreements | Fixed answers since step 11 (`docs/types.md`); a `-c=native` host compiler of the other family can disagree on `__builtin_types_compatible_p` |
| `-E` re-spelling | Kept in a reduced form (cccc attributes dropped, standard ones follow `--std`, the rest print as `__attribute__`); the issue listed it for removal. Revisit with the attribute pass-through item |
| Self-hosting | Gone in m0 with `--use-system-headers`: cccc no longer compiles itself. Returns when the bundled C23 header set is complete enough to build cccc's own sources (`docs/selfhosting.md` is a stub until then) |
| Guest POSIX layer | Gone in m0: every POSIX header and native, `--posix-emulation`, `CCCC_HAS_NDBM`, canonical `_SC_*`/`_PC_*`/`SCHED_*` numbering, the SIGEV_THREAD/aio delivery path, and the non-C23 extras of the kept headers (`popen`, `getline`, `setenv`, `strtok_r`, `clock_gettime`, `sigaction`, `newlocale`, `posix_memalign`, `reallocarray`, `sigsetjmp`). Returns, if at all, as a library on the m1 seams. Async signals reduce to C `signal()`/`raise()`; the `SigSlot` mask/`SA_NODEFER` delivery code is left in `signal.c` and can go with the signal rework |
| Comptime capability classes | `net` and `ipc` are gone with the sockets and System V calls; `exec` holds `system` only. The class set is redesigned with the comptime API |
| Host data objects | Comptime binds only `stdin`/`stdout`/`stderr`; the `environ`/`optind` binding tests are deleted. The generic mechanism (`cc_register_cdata`, `HOST_DATA`) stays |
| FFI by-value structs | `test_ffi_struct_byval_arg` is deleted: no C23 library function takes a struct by value. Cover the path with a `dlopen`ed helper library |
| Sandbox probes | The `--sandbox` raw `syscall()` probe and the leaked-descriptor output-capture test are deleted: `syscall`, `socket`, `dup` and `bind` are not guest-callable. Landlock/seccomp enforcement itself stays; probe it from a library once the m1 seams exist |
| Host-range release | Comptime host ranges owned by libc (`glob`, `fts`, `readdir`) had release hooks; with those gone the `host_released` and `host_free` tests are deleted, the hook mechanism stays unexercised |
| Per-file macro isolation | Gone: every file-scope `#define` reaches comptime. A macro that collides with `reflection.h` names is not hidden; per-body isolation stays |
| POSIX constants in kept headers | `<errno.h>` still carries the POSIX `E*` codes, `<signal.h>` the POSIX `SIG*` numbers and `<time.h>`'s `struct tm` the `tm_gmtoff`/`tm_zone` members, all host values; C23 needs only `EDOM`/`EILSEQ`/`ERANGE`, six signals and neither member. The header rewrite decides; `<threads.h>` takes `thrd_busy`/`thrd_timedout`/`thrd_nomem` from `EBUSY`/`ETIMEDOUT`/`ENOMEM` today |
| Implicit `alloca` | `parse_decl.c` declares a global `alloca` (VLAs lower through it); it is not C23 and is visible to user code. Hide it behind `__builtin_alloca` |
| `-idirafter` demotion | `run_native_backend` demotes every bundled include directory to `-idirafter` so `-I./include` does not shadow the host headers a `#include_next` hand-off reaches. Only `errno.h`, `fenv.h`, `locale.h` and a few others hand off now; check whether the demotion, `cccc_bundled_include_dirs` and `find_cccc_bundled_header_path` can be simplified, or go with the header rewrite |

## Seam inventory

Every place `src/core/` (and `src/stdlib/`) still reaches into `src/cccc/`, from the symbols each object file leaves undefined and from `#include` lines. m0 places each file whole; m1 turns these into callbacks or moves the callee.

| Seam | Edges | m1 item |
|---|---|---|
| Parse-site comptime calls | `parse_core`, `parse_decl`, `parse_init`, `parse_postfix`, `parse_stmt`, `parse_types`, `parse_analysis` call `cc_expand_const_macro_calls`, `cc_execute_attribute_macro`, `cc_comptime_resolve_{tag,var,typename}`, `cc_eager_expand_macro_call`, `cc_expr_contains_macro_call`, `cc_check_macro_arity`, `cc_is_dropped_comptime_global` (`macros.c`) | Parse-site hooks |
| Builtin signatures | `parse_decl` calls `cccc_builtin_note_signature`, `parse_postfix` calls `cccc_comptime_handle_add` (`comptime_args.c`); `parse_core` calls `__builtin_ensure_string_h_decls` (`reflection.c`) | Comptime API redesign |
| VM runs comptime | `vm.c` (with `ops.c`) calls eleven `cccc_comptime_*` functions (`comptime_args.c`), `cccc_comptime_enforce` (`comptime_policy.c`), `cc_builtins` (`macros.c`) and `__builtin_current_vm` (`reflection.c`) | "Run this bytecode" entry, comptime policy as a pass |
| VM runs tooling | `vm.c` calls `cc_debug_repl`, `debugger_check_breakpoint`, `debugger_check_watchpoint`, `debugger_init`, `debugger_run` (`debugger.c`) and `cccc_watch_pending`, `cc_watch_apply` (`reload.c`); `host_signal.c` calls `cc_debug_repl_host_fault` | Driver API |
| Debugger address check | `dump.c` calls `cc_is_valid_vm_address`, defined in `debugger.c` | Move to the VM when the debugger is split |
| Preprocessor emit and URLs | `preprocess.c` calls `cc_record_emit_source` (`macros.c`) and `is_url` (`url_fetch.c`); `serialize_program.c` calls `is_url` | Pragma definitions; URL include as a reader or driver feature |
| Test harness | `serialize_program.c` reads `ret_fields_pending` (`testing.c`) to emit the `--testing=native` harness | Test mode as a library |
| Shared headers | `src/cccc.h` (4,993 lines) and `src/internal.h` stay in `src/` and carry comptime, debugger, test and watch state in `VirtualMachine`/`Compiler` (about 190 and 35 mentions); `internal.h` includes `comptime_policy.h`; `preprocess.c` and `std_table.c` include `cccc/reflection.h` | Core/cccc boundary: split the headers per side |

Placed in core because core uses them: `wait_stop.h` (`exec.c`, `codegen_addr.c`) and `json.c` (`dump.c`; also serves `--ffi-decls`). `src/stdlib/`, `src/shims/` and `src/backtrace/` stay where they are and count as core.

Not seams: `serialize_*` reaching `dump.c`, and `ops.c`, which `vm.c` includes.
