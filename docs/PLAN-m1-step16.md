# m1 step 16: Header rewrite

**Status: done, Linux unverified.** Part of [PLAN-m1.md](PLAN-m1.md), issue [#37](https://github.com/takeiteasy/cccc/issues/37). The bundled headers hold the C23 surface and take every host-dependent value from the host cccc runs on.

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

## Not done

| Item | Note |
|---|---|
| `wcstoimax`, `wcstoumax` | Not provided |
| Linux aarch64 and x86_64 | Not run: the `fpos_t`, `struct lconv` order, `int_fast` and `L_tmpnam` values were taken from the glibc headers from memory. Run `test`, `test_native_loose` and `test_smoke` in the Linux containers before release |
