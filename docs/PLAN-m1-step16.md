# m1 step 16: Header rewrite

**Status: done.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#37](https://github.com/takeiteasy/cccc/issues/37). The bundled headers hold the C23 surface and take every host-dependent value from the host cccc runs on.

## Decisions

| Question | Decision |
|---|---|
| `<errno.h>`, `<signal.h>` | C23 only: `EDOM`, `ERANGE`, `EILSEQ` (host value) and the six C signals. `SIGTRAP` stays as a documented extension, because `raise(SIGTRAP)` enters the debugger |
| `struct tm` | The host's `mktime`, `timegm` and `localtime_r` write the whole host struct through guest pointers, so the two extra members stay as reserved `__tm_gmtoff` and `__tm_zone` |
| `thrd_*` codes | `thrd_success` 0, `thrd_busy` 1, `thrd_error` 2, `thrd_nomem` 3, `thrd_timedout` 4 (glibc's order); the shims map pthread errnos to them |
| Host hand-offs | No header has an `#else #include_next`. A native build leaves a directory holding cccc's headers off the host compile line (`cc_native_build`, `push_compile_flags`), so the host never reads them |
| Bundled-directory test | A `-I` directory counts as cccc's only when its copy of a header matches the embedded one (`path_is_cccc_copy`), not when it merely holds a file with a standard name |

## Fixed on the way

| Problem | Fix |
|---|---|
| `fpos_t` was 8 bytes; glibc's is 16, so `fgetpos` wrote past the guest object | Sized from the host (`__CCCC_SIZEOF_FPOS_T__`) |
| `L_tmpnam` was 20; macOS writes up to 1024 bytes | `BUFSIZ`, `FILENAME_MAX`, `FOPEN_MAX`, `L_tmpnam` and `TMP_MAX` come from the host (`init_stdio_macros`) |
| `struct lconv` lacked the C99 `int_*` members | Added, in each host's member order |
| `<stdint.h>` had no least or fast types, `_WIDTH` macros, or `INT64_C` matching `int64_t` | Rewritten; the fast types follow the host |
| `<inttypes.h>` had six macros | Every `PRI*`/`SCN*` macro, `imaxabs`, `imaxdiv`, `strtoimax`, `strtoumax` |

## Outcome

| Check | Result |
|---|---|
| `test`, `test_extra`, `test_native_loose` (macOS) | Pass |
| `test`, `test_native_loose`, `test_smoke`, `test_misc` (Linux arm64) | Pass |
| `test_vm`, `test_native_loose`, `test_smoke`, `test_misc` (Linux amd64) | Pass |

Linux found two faults the macOS run hid: glibc's `cbrt(27)` is not exactly 3, so `rootn` polishes it, and `char` is unsigned on aarch64 Linux, so a test cannot compare `lconv` members with `CHAR_MAX`.

## Not done

| Item | Note |
|---|---|
| `wcstoimax`, `wcstoumax` | [#280](https://github.com/takeiteasy/cccc/issues/280) |
| Flaky `munmap_chunk` abort in `test_destroy_forgets_lock_order` under parallel load on Linux arm64 | [#281](https://github.com/takeiteasy/cccc/issues/281) |
