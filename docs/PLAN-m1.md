# m1: extension points

**Status: in progress; ordered into steps, tracked by epic [#43](https://github.com/takeiteasy/cccc/issues/43).** Part of [PLAN.md](PLAN.md). m1 adds the seams the m2+ libraries are built on and makes the core its own library target.

## Done when

- Every row of [Items](#items) is in place.
- The core builds as its own library target, an include-direction check keeps `src/core/` from including `src/cccc/`, and `examples/embed/` embeds it through the public headers.
- Test mode and the build tool run as comptime libraries; the `--build` scaffolding is gone.
- The suites run on the comptime test library.

## Items

| Item | Notes |
|---|---|
| Shared call checker | Parsed and built code checked by one function (P1a of `docs/PLAN-hooks.md` at `bf1220f1`) |
| Typed passes | Rewrite a typed function body or the whole unit after checking |
| Parse-site hooks | The parser calls comptime for a construct it cannot resolve (`docs/PLAN-hooks.md` at `bf1220f1`) |
| Syntax macros and readers | Tokens in, tokens out; raw text in. `examples/ccccl/` (cut in m0) returns as the first reader test |
| `@` shorthand | `@name` for `[[...]]`, in core ([rules](#-shorthand)) |
| Operator definitions | Infix and prefix, with a precedence; `^^` and `<=>` are the first users (`^^name` is `__cccc_reflect(name)` until then) |
| Namespaced attribute definitions | Handlers keyed by namespace and name, `[[cccc::comptime(attribute("ns", "name"))]]` for `[[ns::name]]`, so libraries cannot collide with each other or with built-ins; a handler that names no namespace is `cccc`; today's lookup (`find_attribute_macro`) matches the bare name only |
| Pragma definitions | `[[cccc::comptime(pragma("ns", "name"))]]` handlers for line pragmas and `begin`/`end` blocks, defined before use; `_Pragma` works through them |
| Driver API | `CompileFile`, `AddPass`, `RunVM`, `RunNative`, `Spawn` |
| Debugger split | The engine (breakpoints, watchpoints, stepping, frame operations, `cc_is_valid_vm_address`, fault stops) in core behind a `VmDebugHooks` struct; the REPL UI in cccc as `cccc debug` |
| VM safety | Trunk's `-0`..`-3` detectors ported back into the core VM, reporting through the debugger hooks' fault slot ([Safety](PLAN.md#safety)) |
| CLI for libraries | Subcommands own their argv (`cccc run`, `cccc test`, `cccc build`, `cccc debug`); a bare `cccc file.c` compiles and `cccc run` runs; add-ons load with `--use=lib` and read `-X key=value`. Project commands in `.cccc.toml` are trust class |
| Comptime API redesign | Around passes and hooks |
| Test mode and build as libraries | Test mode as an `after_unit` pass; `--build` scaffolding removed once `cccc build` runs `build.c` |
| Test suite rewrite | The suites rewritten on the comptime test library |
| Threading rework | The VM's thread support rebuilt around the C11 `<threads.h>` model |
| Header split | `src/cccc.h` includes only the public API headers; `src/internal.h` is split per subsystem and removed |
| Embeddable core | Core library target and include-direction check, starting from the [seam inventory](#seam-inventory); the serializer stays in core; `examples/embed/` |
| Minimal builds | Build-time options that leave optional parts out of the core library and the `cccc` binary, the serializer and VM safety among them |
| Header rewrite | Fresh C23 set matching each host's ABI |
| Comptime headers | `reflection.h` split into topic headers; comptime, test and build headers included explicitly |
| Attribute pass-through | Opaque slots for unknown attributes, `__declspec`, asm labels, pragmas |

## Steps

Hooks and passes first, since everything else registers through them. The comptime API is redesigned right after them, so syntax macros, operators and attribute and pragma definitions are built on the new API once. Tooling follows; VM safety comes right after the driver API, so the debugger hooks get their fault slot when they are designed. Then the libraries that replace test mode and `--build`, then the headers; the header split and the embeddable core come last because every earlier step removes seam edges, and minimal builds need the finished boundary.

| # | Step | Issue | Notes |
|---|---|---|---|
| 1 | Shared call checker | [#23](https://github.com/takeiteasy/cccc/issues/23) | Done. One checker (`call_check_*` in `parse_postfix.c`) serves the parser, `MakeFuncCall` and the `Quote()` splice recheck; a struct argument of another type is an error |
| 2 | Parse-site hooks | [#24](https://github.com/takeiteasy/cccc/issues/24) | Done. Core reaches comptime through `src/core/parse_site.c` (`ParseSite`); member-call hooks register with `RegisterMemberHook`; methods on hooks are m2+ |
| 3 | Typed passes | [#25](https://github.com/takeiteasy/cccc/issues/25) | Done. `run_passes` runs after macro expansion; passes register with `RegisterPass` (`PASS_FUNCTION` returns the new body, `PASS_UNIT` walks the program); node setters came with step 4. No seam edges: everything is in `src/cccc/` |
| 4 | Comptime API redesign | [#26](https://github.com/takeiteasy/cccc/issues/26) | Done. The VM reaches comptime through `ComptimeVmHooks` and `cc_run_comptime`; capability classes are `fs`, `process`, `dlopen`, `thread`; host ranges are a fixed table; user macros do not expand in `reflection.h`; `RegisterPass`/`RegisterMemberHook`; node setters and `ReplaceNode`; `Serialize`, `EnumToString` and the builder-context stack (except `WithFn`/`WithLoop`) are cut; getters drop `Get` and function accessors are `Fn*` |
| 5 | Syntax macros and readers | [#27](https://github.com/takeiteasy/cccc/issues/27) | Done ([PLAN-m1-step5.md](PLAN-m1-step5.md)): pattern and cursor syntax macros, readers, backtick token quotes, `examples/ccccl/` as a `lisp` reader. Repetition groups are m2+; pragma-block and whole-file readers are step 8 |
| 6 | Operator definitions | [#28](https://github.com/takeiteasy/cccc/issues/28) | Done ([PLAN-m1-step6.md](PLAN-m1-step6.md)): infix, prefix and postfix definitions as an attribute on functions and comptime functions ([#82](https://github.com/takeiteasy/cccc/issues/82)); built-in `^^` and `<=>`. `@` is reserved for the [shorthand](#-shorthand) |
| 7 | Namespaced attribute definitions | [#29](https://github.com/takeiteasy/cccc/issues/29) | Done ([PLAN-m1-step7.md](PLAN-m1-step7.md)): handlers keyed by namespace and name, reached only through the namespace; the [`@` shorthand](#-shorthand) |
| 8 | Pragma definitions | [#30](https://github.com/takeiteasy/cccc/issues/30) | Done ([PLAN-m1-step8.md](PLAN-m1-step8.md)): line and block handlers, `#pragma cccc reader`, one-line `comptime`/`shared` includes |
| 9 | Attribute pass-through | [#31](https://github.com/takeiteasy/cccc/issues/31) | Done ([PLAN-m1-step9.md](PLAN-m1-step9.md)): inert GNU attributes and `__declspec` printed in lowered C, `weak`/`alias` linked, `mode`/`transparent_union`/`may_alias` modelled, `-E` re-spelling kept. `#pragma GCC visibility` regions are carried per declaration; other unknown pragmas still print at the top |
| 10 | Driver API and debugger split | [#32](https://github.com/takeiteasy/cccc/issues/32) | Planned ([PLAN-m1-step10.md](PLAN-m1-step10.md)): `VmDebugHooks` (stop, watch access, fault report, watch reload) replaces the VM's calls into `debugger.c` and `reload.c`; the breakpoint, step and frame-operation engine and `cc_is_valid_vm_address` move to core; the REPL stays in cccc |
| 11 | VM safety | [#254](https://github.com/takeiteasy/cccc/issues/254) | Planned ([PLAN-m1-step11.md](PLAN-m1-step11.md)): port `-0`..`-3` from trunk (`f31b3b21` is the reference), docs and tests with it; reports through the step-10 fault slot; `bench_compare` re-run |
| 12 | CLI for libraries | [#33](https://github.com/takeiteasy/cccc/issues/33) | `cccc run` runs; bare `cccc file.c` compiles; `cccc debug` runs the debugger UI; safety flags belong to `run`, `debug` and `test` |
| 13 | Test mode and build as libraries | [#34](https://github.com/takeiteasy/cccc/issues/34) | `--build` is removed here; every caller migrates in the same step |
| 14 | Test suite rewrite | [#35](https://github.com/takeiteasy/cccc/issues/35) | |
| 15 | Threading rework | [#36](https://github.com/takeiteasy/cccc/issues/36) | Takes the `SigSlot` code in `signal.c` with it: no signal item exists |
| 16 | Header rewrite | [#37](https://github.com/takeiteasy/cccc/issues/37) | |
| 17 | Header split | [#77](https://github.com/takeiteasy/cccc/issues/77) | `cccc.h` becomes the public umbrella; `internal.h` split and removed; tooling state leaves `VirtualMachine`/`Compiler` |
| 18 | Embeddable core | [#78](https://github.com/takeiteasy/cccc/issues/78) | Library target, include-direction check, `examples/embed/`; the serializer stays in core |
| 19 | Minimal builds | [#79](https://github.com/takeiteasy/cccc/issues/79) | Build-time options for leaving optional parts out (serializer, VM safety, ...) |
| 20 | Close out | [#39](https://github.com/takeiteasy/cccc/issues/39) | Acceptance on three platforms and the sanitizers, benchmarks |

Not yet ordered:

| Item | Issue | After |
|---|---|---|
| Split `reflection.h` into topic headers, keeping it as the umbrella | [#84](https://github.com/takeiteasy/cccc/issues/84) | |
| Include comptime headers explicitly | [#85](https://github.com/takeiteasy/cccc/issues/85) | steps 8 and 13, #84 |

## `@` shorthand

Part of step 7. A rewrite in core before parsing; it never looks up comptime handlers.

| Written | Means |
|---|---|
| `@x`, `x` a C23 standard attribute (`@nodiscard`) | `[[x]]` |
| `@x` otherwise (`@comptime`, `@test`) | `[[cccc::x]]` |
| `@ns::x` (`@gnu::packed`) | `[[ns::x]]` |

Arguments carry over (`@x(args)`), and `-E` treats the result as it treats the `[[...]]` form, so `cccc` attributes are dropped. `@` inside literals, comments and backtick text is left alone. Directive routes (`@comptime #include`) stay cut. `@` is not available to operator definitions.

## Verifying a step

| When | Run |
|---|---|
| Every step | `test`, the loose area targets the step touched, `test_smoke` when smoke scripts change, `tools/doclinks.c` |
| Step 11 | Also `bench_compare`, with slowdowns reported |
| Step 13 onward | The same through `cccc build`, once `--build` is gone |
| Step 20 | The [Done when](#done-when) list, plus `test_extra` and the sanitizers |

## Deferred from m0

m0 only deletes. Gaps found while cutting are recorded here instead of being filled.

| Gap | Notes | Step |
|---|---|---|
| `@name` and backtick templates | Gone in m0, with `^^name`. Back as token quotes and readers (step 5), `^^name` (step 6) and `@name` as the [shorthand](#-shorthand) (step 7) | done |
| Directive routes | Gone in m0 (`@comptime`, `@shared`, `@emit`, `@build`, `@test` on directives, `@define` and friends). Comptime-only and shared includes, emitted directives and mode gates use `#pragma cccc` blocks and the mode macros; a comptime block's `#define` is now an ordinary file-scope macro | done |
| System headers in comptime | `--comptime-include-all` is gone; a system header reaches comptime only through a `comptime` or `shared` block | no action: describes behaviour |
| `mode`, `transparent_union`, `may_alias` | Modelled ([step 9](PLAN-m1-step9.md)) | done |
| `vector_size` | Layout only: size, alignment and elements, no operations. Lowered C spells it `vector_size` | m2+ |
| `_Float128` | glibc's own `<tgmath.h>` needs it, so cccc's copy is always used ([#199](https://github.com/takeiteasy/cccc/issues/199)) | m2+ |
| Inert GNU attributes | `weak` and `alias` implemented; the rest printed in lowered C. `nothrow`, `no_sanitize*`, `availability` and `format_arg` stay ignored ([step 9](PLAN-m1-step9.md)) | done |
| Repetition groups in syntax macros | `$( ... ),*` in patterns and templates (sr.ht #1704); step 5 ships without them, several cases cover most alternatives | m2+ |
| gcc/clang disagreements | Fixed answers since step 11 (`docs/types.md`); a `-c=native` host compiler of the other family can disagree on `__builtin_types_compatible_p` | m2+ |
| `-E` re-spelling | Kept in a reduced form (cccc attributes dropped, standard ones follow `--std`, the rest print as `__attribute__`), so `-E` output feeds gcc and clang | done |
| Self-hosting | Gone in m0 with `--use-system-headers`: cccc no longer compiles itself. Returns when the bundled C23 header set is complete enough to build cccc's own sources (`docs/selfhosting.md` is a stub until then) | m2+ |
| Guest POSIX layer | Gone in m0: every POSIX header and native, `--posix-emulation`, `CCCC_HAS_NDBM`, canonical `_SC_*`/`_PC_*`/`SCHED_*` numbering, the SIGEV_THREAD/aio delivery path, and the non-C23 extras of the kept headers (`popen`, `getline`, `setenv`, `strtok_r`, `clock_gettime`, `sigaction`, `newlocale`, `posix_memalign`, `reallocarray`, `sigsetjmp`). Returns, if at all, as a library on the m1 seams. Async signals reduce to C `signal()`/`raise()`; the `SigSlot` mask/`SA_NODEFER` delivery code is left in `signal.c` and can go with the signal rework | m2+; signal code: 15 |
| Sandbox probes | The `--sandbox` raw `syscall()` probe and the leaked-descriptor output-capture test are deleted: `syscall`, `socket`, `dup` and `bind` are not guest-callable. Landlock/seccomp enforcement itself stays; probe it from a library once the m1 seams exist | 14 |
| POSIX constants in kept headers | `<errno.h>` still carries the POSIX `E*` codes, `<signal.h>` the POSIX `SIG*` numbers and `<time.h>`'s `struct tm` the `tm_gmtoff`/`tm_zone` members, all host values; C23 needs only `EDOM`/`EILSEQ`/`ERANGE`, six signals and neither member. The header rewrite decides; `<threads.h>` takes `thrd_busy`/`thrd_timedout`/`thrd_nomem` from `EBUSY`/`ETIMEDOUT`/`ENOMEM` today | 16 |
| `-idirafter` demotion | `run_native_backend` demotes every bundled include directory to `-idirafter` so `-I./include` does not shadow the host headers a `#include_next` hand-off reaches. Only `errno.h`, `fenv.h`, `locale.h` and a few others hand off now; check whether the demotion, `cccc_bundled_include_dirs` and `find_cccc_bundled_header_path` can be simplified, or go with the header rewrite | 16 |

## Seam inventory

Every place `src/core/` (and `src/stdlib/`) still reaches into `src/cccc/`, from the symbols each object file leaves undefined and from `#include` lines. m0 places each file whole; m1 turns these into callbacks or moves the callee.

| Seam | Edges | m1 item |
|---|---|---|
| VM runs tooling | `vm.c` calls `cc_debug_repl`, `debugger_check_breakpoint`, `debugger_check_watchpoint`, `debugger_init`, `debugger_run` (`debugger.c`) and `cccc_watch_pending`, `cc_watch_apply` (`reload.c`); `host_signal.c` calls `cc_debug_repl_host_fault` | step 10, Driver API |
| Debugger address check | `dump.c` calls `cc_is_valid_vm_address`, defined in `debugger.c` | step 10, moves to core with the debugger engine |
| Preprocessor URLs | `preprocess.c` and `serialize_program.c` call `is_url` (`url_fetch.c`) | step 10, URL include as a reader or driver feature |
| Test harness | `serialize_program.c` reads `ret_fields_pending` (`testing.c`) to emit the `--testing=native` harness | step 13, Test mode as a library |
| Shared headers | `src/cccc.h` (5,139 lines) and `src/internal.h` stay in `src/` and carry comptime, debugger, test and watch state in `VirtualMachine`/`Compiler` (about 190 and 35 mentions); `internal.h` includes `comptime_policy.h`; `preprocess.c` and `std_table.c` include `cccc/reflection.h` | step 17, Header split |

Placed in core because core uses them: `wait_stop.h` (`exec.c`, `codegen_addr.c`) and `json.c` (`dump.c`; also serves `--ffi-decls`). `src/stdlib/`, `src/shims/` and `src/backtrace/` stay where they are and count as core.

Not seams: `serialize_*` reaching `dump.c`, and `ops.c`, which `vm.c` includes.
