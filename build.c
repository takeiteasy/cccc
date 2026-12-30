// build.c — self-hosting build script for CCCC.
//
// The main build is `make` (see Makefile), which produces ./cccc. This script
// is the same build expressed through cccc's own cccc build API, and drives the
// extra targets (tests, sanitizers, fuzzing, ...):
//   ./cccc build build.c [NAME]
// The default build produces build/cccc.
//
// Selective builds via --target=NAME:
//   cccc_asan          AddressSanitizer + UBSan build  → cccc-asan
//   cccc_ubsan         UndefinedBehaviourSanitizer      → cccc-ubsan
//   cccc_tsan          ThreadSanitizer                  → cccc-tsan
//   cccc_msan          MemorySanitizer (Linux+clang)    → cccc-msan
//   sanitizers         all of the above in one graph
//   fuzz_harness       libFuzzer + ASan harness         → fuzz_harness
//   afl / afl_asan     AFL++ builds (needs afl-clang-fast/afl-clang)
//   bench              hyperfine benchmark
//   bench_compare{,_quick,_json}, profile_cpu, profile_mem, dsym
//   clean, host_tests (also run by test), fuzz_replay, test_smoke,
//   test_leaks, test_safety (the suites with -3 added; part of test_extra),
//   test / test_vm /
//   test_native / test_release / test_msan / test_ubsan /
//   test_asan / test_asan_loose / test_tsan;
//   test_extra (the loose tests) = test_warnings / test_serialize /
//   test_build_mode / test_macros / test_misc /
//   test_native_loose (the loose tests as native builds) docs Doxygen HTML API
//   docs for include/cccc/*.h (needs doxygen) build_cache_toolchain_smoke
//   regression guard (same-arch, different-compiler-family --cache reuse;
//   skips if only one compiler family is on PATH) linux_amd64_build /
//   linux_aarch64_build    build the Colima container image linux_amd64_smoke /
//   linux_aarch64_smoke    + container arch/exit-42 sanity check
//   linux_amd64_test / linux_aarch64_test      + the suites
//   linux_amd64_msan_test                      + cccc-msan build + the suites
//   (known-noise)
//
// Not covered here: cross-compiling for a 4th Colima profile or other
// architectures not listed above.

#include <cccc/building.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- libffi (vendor/libffi plus the src/ffi/ config) -----------------------
// Built once as a static library that every cccc-family target links, with
// its own flags (no -std=c23, warnings off). Sanitizer builds link the same
// uninstrumented archive.

#define LIBFFI_DIR "vendor/libffi"

static const char *libffi_arch(Builder *ctx) {
    const char *m = CaptureCommand(ctx, "uname -m");
    return (m && (strstr(m, "x86_64") || strstr(m, "amd64"))) ? "x86"
                                                              : "aarch64";
}

static BuildTarget *make_libffi(Builder *ctx) {
    static BuildTarget *lib;
    if (lib)
        return lib;
    const char *arch = libffi_arch(ctx);
    lib              = StaticLib(ctx, "ffi");
    AddCFlag(lib, "-fPIC");
    AddCFlag(lib, "-O2");
    AddCFlag(lib, "-g");
    AddCFlag(lib, "-w");
    if (strcmp(BuildHost(ctx), "linux") == 0)
        AddDefine(lib, "_GNU_SOURCE", (const char *)0);
    AddInclude(lib, "src/ffi");
    AddInclude(lib, LIBFFI_DIR "/include");
    char arch_dir[64];
    snprintf(arch_dir, sizeof arch_dir, LIBFFI_DIR "/src/%s", arch);
    AddInclude(lib, arch_dir);
    AddSource(lib, LIBFFI_DIR "/src/prep_cif.c");
    AddSource(lib, LIBFFI_DIR "/src/types.c");
    AddSource(lib, LIBFFI_DIR "/src/raw_api.c");
    AddSource(lib, LIBFFI_DIR "/src/java_raw_api.c");
    AddSource(lib, LIBFFI_DIR "/src/closures.c");
    AddSource(lib, LIBFFI_DIR "/src/tramp.c");
    AddSource(lib, LIBFFI_DIR "/src/debug.c");
    if (strcmp(arch, "x86") == 0) {
        AddSource(lib, LIBFFI_DIR "/src/x86/ffi64.c");
        AddSource(lib, LIBFFI_DIR "/src/x86/ffiw64.c");
        AddSource(lib, LIBFFI_DIR "/src/x86/unix64.S");
        AddSource(lib, LIBFFI_DIR "/src/x86/win64.S");
    } else {
        AddSource(lib, LIBFFI_DIR "/src/aarch64/ffi.c");
        AddSource(lib, LIBFFI_DIR "/src/aarch64/sysv.S");
    }
    return lib;
}

// ---- libcurl (optional; controlled by CCCC_HAS_CURL env var) -------------

static void maybe_add_curl(Builder *ctx, BuildTarget *t) {
    const char *v = GetEnv(ctx, "CCCC_HAS_CURL");
    if (!v || strcmp(v, "0") == 0)
        return;
    AddDefine(t, "CCCC_HAS_CURL", "1");
    if (HaveTool(ctx, "pkg-config") && PkgConfig(t, "libcurl") == 0)
        return;
    if (strcmp(BuildHost(ctx), "darwin") == 0) {
        AddInclude(t, "/opt/homebrew/opt/curl/include");
        AddInclude(t, "/usr/local/opt/curl/include");
        AddInclude(t, "/opt/homebrew/include");
        AddLibPath(t, "/opt/homebrew/opt/curl/lib");
        AddLibPath(t, "/usr/local/opt/curl/lib");
        AddLibPath(t, "/opt/homebrew/lib");
    } else {
        AddInclude(t, "/usr/include");
        AddInclude(t, "/usr/local/include");
    }
    AddLib(t, "curl");
}

// ---- libbacktrace (vendor/libbacktrace submodule + src/backtrace/ overlay) --
// Compiled with distinct flags: no -std=c23 (sources are C99/C11), separate
// warning suppressions, and platform-specific format reader. The hand-written
// config.h/backtrace-supported.h live in src/backtrace/; everything else comes
// from the submodule. An uninitialised submodule builds without libbacktrace,
// like CCCC_HAS_BACKTRACE=0.
//
// CCCC_HAS_BACKTRACE=0 opt-out: returns NULL instead of declaring the
// "backtrace" target at all. add_cccc_flags() already treats a NULL `bt` as
// "no libbacktrace" (skips the CCCC_HAS_BACKTRACE define, the include path,
// and the LinkWith) -- every one of the ~25 call sites that thread `bt`
// through was already written against that contract from onward, so
// this opt-out needed no changes anywhere else.

#define LIBBACKTRACE_DIR "vendor/libbacktrace"

// Named variant: lets a graph that needs two libbacktrace archives at
// once avoid the duplicate-target-name check (Step 1).
// make_libbacktrace(ctx) below is the common case: same body, fixed name.
static BuildTarget *make_libbacktrace_named(Builder *ctx, const char *name) {
    const char *has_bt = GetEnv(ctx, "CCCC_HAS_BACKTRACE");
    if (has_bt && strcmp(has_bt, "0") == 0)
        return NULL;
    if (!FileExists(ctx, LIBBACKTRACE_DIR "/backtrace.c")) {
        static bool warned;
        if (!warned)
            fprintf(stderr,
                    "note: building without libbacktrace; run `git submodule "
                    "update --init` to enable it\n");
        warned = true;
        return NULL;
    }
    BuildTarget *bt = StaticLib(ctx, name);
    AddCFlag(bt, "-O2");
    AddCFlag(bt, "-fPIC");
    AddCFlag(bt, "-g");
    AddCFlag(bt, "-std=c11");
    AddCFlag(bt, "-Wno-unused-parameter");
    AddCFlag(bt, "-Wno-unused-variable");
    AddCFlag(bt, "-Wno-missing-field-initializers");
    AddCFlag(bt, "-Wno-shift-count-overflow");
    AddCFlag(bt, "-Wno-implicit-function-declaration");
    AddCFlag(bt, "-Wno-deprecated-declarations");
    if (strcmp(BuildHost(ctx), "linux") == 0)
        // elf.c's phdr_callback() needs the full (non-forward-declared)
        // struct dl_phdr_info from <link.h>, only visible under
        // _GNU_SOURCE on glibc. Without this every build.c target that
        // links libbacktrace fails to compile on Linux (Makefile:176 has
        // always had this; build.c never did until Step 5 actually
        // exercised a Linux build).
        AddDefine(bt, "_GNU_SOURCE", (const char *)0);
    AddInclude(bt, "src/backtrace");
    AddInclude(bt, LIBBACKTRACE_DIR);
    // Common sources (platform-independent)
    AddSource(bt, LIBBACKTRACE_DIR "/backtrace.c");
    AddSource(bt, LIBBACKTRACE_DIR "/atomic.c");
    AddSource(bt, LIBBACKTRACE_DIR "/dwarf.c");
    AddSource(bt, LIBBACKTRACE_DIR "/fileline.c");
    AddSource(bt, LIBBACKTRACE_DIR "/mmap.c");
    AddSource(bt, LIBBACKTRACE_DIR "/mmapio.c");
    AddSource(bt, LIBBACKTRACE_DIR "/posix.c");
    AddSource(bt, LIBBACKTRACE_DIR "/print.c");
    AddSource(bt, LIBBACKTRACE_DIR "/simple.c");
    AddSource(bt, LIBBACKTRACE_DIR "/sort.c");
    AddSource(bt, LIBBACKTRACE_DIR "/state.c");
    // Platform-specific debug format reader
    if (strcmp(BuildHost(ctx), "darwin") == 0)
        AddSource(bt, LIBBACKTRACE_DIR "/macho.c");
    else
        AddSource(bt, LIBBACKTRACE_DIR "/elf.c");
    return bt;
}

static BuildTarget *make_libbacktrace(Builder *ctx) {
    return make_libbacktrace_named(ctx, "backtrace");
}

// ---- Common compile + link flags for all cccc-family targets --------------
//
// add_cccc_flags_opt() takes an explicit host-compiler optimization flag so
// callers can pick a build mode:
//   - "-O0" (debug, the default): safety checks + fast iteration, what every
//     existing target used before build modes existed.
//   - "-O2" (release): what tools/release.sh and the `release` target below
//     build with, plus -DNDEBUG. This is the *host* compiler optimizing the
//     cccc binary itself -- unrelated to CCCC's own guest-side `--optimize`
//     bytecode passes or the `-0`/`-1`/`-2`/`-3` guest safety levels, which
//     this does not change.
//   - "-O1"/"-O3" (opt_test_* targets below): not shipped, exist only to run
//     the test suite against cccc built at those levels, to catch UB the
//     interpreter gets away with at -O0 (aliasing, uninitialized reads,
//     signed overflow) that only misbehaves once the host compiler starts
//     optimizing across it.
// -g is kept in every mode, including release: symbols are stripped at
// packaging time (see tools/release.sh), not compile time, so a release
// binary a user hands back a crash report from is still debuggable.

// src/core/std_table.c, src/core/shim_table.c and src/cccc/std_headers.c embed
// every bundled header and native build shim chunk with `.incbin`, which the
// host compiler's depfile never reports, so they get a library of their own
// whose inputs are those files: editing one recompiles only these files.
static bool building_embed_lib;
static bool building_core_lib;
static BuildTarget *embed_lib(Builder *ctx, BuildTarget *bt);

static const char *const cccc_source_globs[] = {
    "src/stdlib/*.c", "src/core/*.c", "src/cccc/*.c", "vendor/*.c",
    NULL};

static void add_cccc_includes(BuildTarget *t) {
    AddInclude(t, "src/core");
    if (!building_core_lib) // the core library never sees src/cccc headers
        AddInclude(t, "src/cccc");
    AddInclude(t, "vendor");
}

// gcc 13 only knows -std=c2x; the answer is kept per compiler.
static const char *host_cstd(Builder *ctx) {
    static char        cached[256];
    static const char *answer;
    const char        *cc = GetEnv(ctx, "CCCC_BUILD_CC");
    if (!cc || !*cc)
        cc = "cc";
    if (answer && !strcmp(cached, cc))
        return answer;
    char cmd[512];
    snprintf(cmd, sizeof cmd,
             "%s -std=c23 -x c -E /dev/null >/dev/null 2>&1 && echo c23",
             cc);
    const char *out = CaptureCommand(ctx, cmd);
    snprintf(cached, sizeof cached, "%s", cc);
    answer = out && strstr(out, "c23") ? "-std=c23" : "-std=c2x";
    return answer;
}

static void add_cccc_flags_opt(Builder *ctx, BuildTarget *t, BuildTarget *bt,
                               const char *opt_flag) {
    add_cccc_includes(t);
    AddCFlag(t, "-Wall");
    AddCFlag(t, "-Wframe-larger-than=131072");
    AddCFlag(t, opt_flag);
    AddCFlag(t, "-g");
    AddCFlag(t, host_cstd(ctx));
    AddCFlag(t, "-Wno-deprecated-declarations");
    AddCFlag(t, "-Wno-switch");
    AddCFlag(t, "-pthread");
    AddLdFlag(t, "-pthread");
    if (strcmp(BuildHost(ctx), "linux") == 0) {
        AddDefine(t, "_DEFAULT_SOURCE", (const char *)0);
        AddDefine(t, "_POSIX_C_SOURCE", "200809L");
        AddLib(t, "m");
    } else if (strcmp(BuildHost(ctx), "darwin") == 0) {
        // src/cccc/watch.c's dmon backend is FSEvents.
        AddLdFlag(t, "-framework");
        AddLdFlag(t, "CoreServices");
    }
    AddInclude(t, "src/ffi");
    AddInclude(t, LIBFFI_DIR "/include");
    {
        char arch_dir[64];
        snprintf(arch_dir, sizeof arch_dir, LIBFFI_DIR "/src/%s",
                 libffi_arch(ctx));
        AddInclude(t, arch_dir);
    }
    LinkWith(t, make_libffi(ctx));
    maybe_add_curl(ctx, t);
    if (bt) {
        AddDefine(t, "CCCC_HAS_BACKTRACE", "1");
        AddInclude(t, "src/backtrace");
        AddInclude(t, LIBBACKTRACE_DIR);
        LinkWith(t, bt);
    }
    if (!building_embed_lib && !building_core_lib)
        LinkWith(t, embed_lib(ctx, bt));
    // Git describe stamping for --version. Absent in release
    // tarballs (no .git) -- CCCC_GIT_DESC then falls back to "" (see
    // src/core/version.h) and --version shows CCCC_RELEASE_VERSION alone.
    if (FileExists(ctx, ".git")) {
        const char *desc = CaptureCommand(
            ctx, "git describe --tags --always --dirty 2>/dev/null");
        if (desc && *desc) {
            char quoted[256];
            snprintf(quoted, sizeof(quoted), "\"%s\"", desc);
            AddDefine(t, "CCCC_GIT_DESC", quoted);
        }
    }
}

// Debug mode (the default everywhere except release/opt_test_* below).
static void add_cccc_flags(Builder *ctx, BuildTarget *t, BuildTarget *bt) {
    add_cccc_flags_opt(ctx, t, bt, "-O0");
}

static BuildTarget *embed_lib(Builder *ctx, BuildTarget *bt) {
    static BuildTarget *lib;
    if (lib)
        return lib;
    lib = StaticLib(ctx, "embedded");
    AddSource(lib, "src/core/std_table.c");
    AddSource(lib, "src/core/shim_table.c");
    AddSource(lib, "src/cccc/std_headers.c");
    AddCFlag(lib, "-fPIC");
    AddCFlag(lib, "-fvisibility=hidden");
    building_embed_lib = true;
    add_cccc_flags(ctx, lib, bt);
    building_embed_lib   = false;
    const char **headers = GlobFiles(ctx, "include/*.h");
    for (int i = 0; headers[i]; i++)
        AddInput(lib, headers[i]);
    headers = GlobFiles(ctx, "include/*/*.h");
    for (int i = 0; headers[i]; i++)
        AddInput(lib, headers[i]);
    const char **shims = GlobFiles(ctx, "src/shims/*/*.c");
    for (int i = 0; shims[i]; i++)
        AddInput(lib, shims[i]);
    AddInput(lib, "src/stdlib/wide_bitint/runtime.c");
    AddInput(lib, "src/stdlib/c23_math/runtime.c");
    AddInput(lib, "src/stdlib/c23_mem/runtime.c");
    AddInput(lib, "src/stdlib/c23_strtol/runtime.c");
    AddInput(lib, "src/stdlib/c23_wcstol/runtime.c");
    AddInput(lib, "src/stdlib/overflow/runtime.c");
    return lib;
}

// ---- Source glob shared by all cccc executable targets -------------------

static void add_cccc_sources(Builder *ctx, BuildTarget *t) {
    for (int i = 0; cccc_source_globs[i]; i++)
        AddSourcesGlob(t, cccc_source_globs[i]);
    ExcludeSource(t, "src/core/ops.c");
    ExcludeSource(t, "src/core/std_table.c"); // linked via embed_lib()
    ExcludeSource(t, "src/core/shim_table.c");
    ExcludeSource(t, "src/core/minimal_stubs.c");
    ExcludeSource(t, "src/cccc/std_headers.c");
}

// ---- The core library -------------------------------------------------------

// src/core and src/stdlib as a static library, compiled without the
// src/cccc include root: a core file that includes a cccc header fails here.
// The std/shim tables come from embed_lib() at link time.
// `san` is a sanitizer flag, or NULL; the library then carries it, so the
// executable that links it is instrumented throughout. `minimal` builds the
// embedding variant (CCCC_MINIMAL): no serializer, safety detectors, debugger
// engine or libbacktrace, and src/core/minimal_stubs.c in their place.
static void add_sanitizer(BuildTarget *t, const char *san) {
    AddCFlag(t, san);
    // Any UBSan report aborts, so a regression fails the target.
    if (strstr(san, "undefined"))
        AddCFlag(t, "-fno-sanitize-recover=undefined");
}

static BuildTarget *make_core_lib(Builder *ctx, BuildTarget *bt,
                                  const char *opt_flag, bool ndebug,
                                  const char *san, bool minimal) {
    static BuildTarget *libs[16];
    static const char  *flags[16], *sans[16];
    static bool         mins[16];
    int                 n = 0;
    for (; n < 16 && libs[n]; n++)
        if (!strcmp(flags[n], opt_flag) && mins[n] == minimal &&
            !strcmp(sans[n] ? sans[n] : "", san ? san : ""))
            return libs[n];
    char name[64];
    snprintf(name, sizeof name, "cccc_core%s%s%s%s",
             minimal ? "_min" : "", strcmp(opt_flag, "-O0") ? opt_flag : "",
             san ? "_" : "",
             !san                                  ? ""
             : strstr(san, "address")              ? "asan"
             : strstr(san, "thread")               ? "tsan"
             : strstr(san, "memory")               ? "msan"
                                                   : "ubsan");
    BuildTarget *lib = StaticLib(ctx, name);
    AddSourcesGlob(lib, "src/core/*.c");
    AddSourcesGlob(lib, "src/stdlib/*.c");
    ExcludeSource(lib, "src/core/ops.c");
    ExcludeSource(lib, "src/core/std_table.c");
    ExcludeSource(lib, "src/core/shim_table.c");
    if (minimal) {
        const char **serializer = GlobFiles(ctx, "src/core/serialize_*.c");
        for (int i = 0; serializer[i]; i++)
            ExcludeSource(lib, serializer[i]);
        ExcludeSource(lib, "src/core/safety_heap.c");
        ExcludeSource(lib, "src/core/safety_stack.c");
        ExcludeSource(lib, "src/core/debug.c");
        AddDefine(lib, "CCCC_MINIMAL", "1");
        bt = NULL;
    } else {
        ExcludeSource(lib, "src/core/minimal_stubs.c");
    }
    building_core_lib = true;
    add_cccc_flags_opt(ctx, lib, bt, opt_flag);
    building_core_lib = false;
    if (ndebug)
        AddDefine(lib, "NDEBUG", (const char *)0);
    if (san)
        add_sanitizer(lib, san);
    if (n < 16) {
        libs[n]  = lib;
        flags[n] = opt_flag;
        sans[n]  = san;
        mins[n]  = minimal;
    }
    return lib;
}

// The sources that are not the core library.
static void add_non_core_sources(BuildTarget *t) {
    AddSourcesGlob(t, "src/cccc/*.c");
    AddSourcesGlob(t, "vendor/*.c");
    ExcludeSource(t, "src/cccc/std_headers.c");
}

// ---- Reusable cccc executable factory ------------------------------------

// opt_flag/ndebug let release() and the opt_test_* targets below reuse this
// without duplicating add_cccc_sources()'s exclusion rules.
static BuildTarget *make_cccc_exe_named_opt(Builder *ctx, BuildTarget *bt,
                                            const char *name,
                                            const char *opt_flag, bool ndebug) {
    BuildTarget *t = Executable(ctx, name);
    SetOutput(t, name);
    add_non_core_sources(t);
    LinkWith(t, make_core_lib(ctx, bt, opt_flag, ndebug, NULL, false));
    add_cccc_flags_opt(ctx, t, bt, opt_flag);
    if (ndebug)
        AddDefine(t, "NDEBUG", (const char *)0);
    return t;
}

static BuildTarget *make_cccc_exe_named(Builder *ctx, BuildTarget *bt,
                                        const char *name) {
    return make_cccc_exe_named_opt(ctx, bt, name, "-O0", false);
}

// ---- @build factories (invoked via --target=NAME) --

// Shared by the four cccc_* sanitizer factories below and by sanitizers()
// (which must build all four in ONE graph, so it passes in a single shared
// `bt` -- calling make_libbacktrace() once per factory, as each did
// standalone, would declare four "backtrace" targets in the same graph and
// trip the duplicate-name check added in Step 1).
#define UBSAN_FLAG "-fsanitize=undefined"

// Wall-clock cap per suite step under test_tsan, matching testcheck's own
// default. Suites run in seconds even under ThreadSanitizer, so this is
// deliberately generous: it turns a wedged suite into a fast failure rather
// than bounding a normal run.
#define TSAN_SUITE_TIMEOUT 600

static BuildTarget *make_sanitizer_variant(Builder *ctx, BuildTarget *bt,
                                           const char *name,
                                           const char *sanitize_flag) {
    BuildTarget *t = Executable(ctx, name);
    SetOutput(t, name);
    add_non_core_sources(t);
    LinkWith(t, make_core_lib(ctx, bt, "-O0", false, sanitize_flag, false));
    add_cccc_flags(ctx, t, bt);
    add_sanitizer(t, sanitize_flag);
    AddLdFlag(t, sanitize_flag);
    return t;
}

@build
BuildTarget *cccc_asan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_sanitizer_variant(ctx, bt, "cccc-asan",
                                  "-fsanitize=address,undefined");
}

@build
BuildTarget *cccc_ubsan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_sanitizer_variant(ctx, bt, "cccc-ubsan",
                                  UBSAN_FLAG);
}

@build
BuildTarget *cccc_tsan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_sanitizer_variant(ctx, bt, "cccc-tsan", "-fsanitize=thread");
}

@build
BuildTarget *cccc_msan(Builder *ctx) {
    // MemorySanitizer requires Linux + clang; will fail to link on macOS
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_sanitizer_variant(ctx, bt, "cccc-msan", "-fsanitize=memory");
}

@build
BuildTarget *fuzz_harness(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    BuildTarget *t  = Executable(ctx, "fuzz_harness");
    SetOutput(t, "fuzz_harness");
    add_cccc_sources(ctx, t);
    ExcludeSource(t, "src/cccc/main.c");
    add_cccc_flags(ctx, t, bt);
    AddCFlag(t, "-fsanitize=fuzzer,address");
    AddLdFlag(t, "-fsanitize=fuzzer,address");
    return t;
}

// The embeddable core: link it with libffi (and libbacktrace) and the
// tables in libembedded.a; examples/embed_main.c shows the link line.
@build
BuildTarget *core_lib(Builder *ctx) {
    return make_core_lib(ctx, make_libbacktrace(ctx), "-O0", false, NULL,
                         false);
}

static const char *const comptime_sources[] = {
    "src/cccc/macros.c",          "src/cccc/reflection.c",
    "src/cccc/syntax.c",          "src/cccc/comptime_args.c",
    "src/cccc/comptime_policy.c", "src/cccc/comptime_unit.c", NULL};

// The comptime engine, for hosts that call cc_enable_comptime (make comptime).
// Its header table is in libembedded.a.
@build
BuildTarget *comptime_lib(Builder *ctx) {
    BuildTarget *lib = StaticLib(ctx, "cccc_comptime");
    for (int i = 0; comptime_sources[i]; i++)
        AddSource(lib, comptime_sources[i]);
    add_cccc_flags(ctx, lib, make_libbacktrace(ctx));
    return lib;
}

static BuildTarget *make_core_shared(Builder *ctx, bool comptime) {
    bool         mac = strcmp(BuildHost(ctx), "darwin") == 0;
    BuildTarget *t   = DynamicLib(ctx, "cccc_core");
    AddSourcesGlob(t, "src/core/*.c");
    AddSourcesGlob(t, "src/stdlib/*.c");
    ExcludeSource(t, "src/core/ops.c");
    ExcludeSource(t, "src/core/std_table.c"); // linked via embed_lib()
    ExcludeSource(t, "src/core/shim_table.c");
    ExcludeSource(t, "src/core/minimal_stubs.c");
    if (comptime) {
        ExcludeSource(t, "src/core/no_comptime.c");
        for (int i = 0; comptime_sources[i]; i++)
            AddSource(t, comptime_sources[i]);
    }
    add_cccc_flags(ctx, t, make_libbacktrace(ctx));
    AddCFlag(t, "-fPIC");
    AddCFlag(t, "-fvisibility=hidden");
    // The archives inside are built with every symbol visible.
    AddLdFlag(t, mac ? "-Wl,-exported_symbol,_cc_*" : "-Wl,--exclude-libs,ALL");
    return t;
}

// The core with its tables, libffi and libbacktrace inside, exporting what
// cccc.h declares (make shared).
@build
BuildTarget *core_lib_shared(Builder *ctx) {
    return make_core_shared(ctx, false);
}

// The same with the comptime engine (make shared COMPTIME=1).
@build
BuildTarget *core_lib_shared_comptime(Builder *ctx) {
    return make_core_shared(ctx, true);
}

// tests/smoke/core_shared.sh: a host that loads the library by name.
@build
BuildTarget *core_shared_check(Builder *ctx) {
    BuildTarget *t = Executable(ctx, "core_shared_check");
    AddSource(t, "tests/smoke/core_shared_check.c");
    AddCFlag(t, host_cstd(ctx));
    AddInclude(t, "src/core");
    if (strcmp(BuildHost(ctx), "linux") == 0)
        AddLib(t, "dl");
    return t;
}

// The embedding variant: parser and VM only (make lib MINIMAL=1).
@build
BuildTarget *core_lib_minimal(Builder *ctx) {
    return make_core_lib(ctx, NULL, "-O0", false, NULL, true);
}

// A host program built against the public headers and the minimal library.
static BuildTarget *minimal_host(Builder *ctx, const char *name,
                                 const char *source) {
    BuildTarget *t = Executable(ctx, name);
    SetOutput(t, name);
    AddSource(t, source);
    LinkWith(t, make_core_lib(ctx, NULL, "-O0", false, NULL, true));
    building_core_lib = true;
    add_cccc_flags_opt(ctx, t, NULL, "-O0");
    building_core_lib = false;
    LinkWith(t, embed_lib(ctx, NULL));
    return t;
}

// examples/embed_main.c: a host program built against the public headers only.
@build
BuildTarget *embed_example(Builder *ctx) {
    return minimal_host(ctx, "embed_example", "examples/embed_main.c");
}

// tests/smoke/core_minimal.sh: what the minimal library refuses.
@build
BuildTarget *core_minimal_check(Builder *ctx) {
    return minimal_host(ctx, "core_minimal_check",
                        "tests/smoke/core_minimal_check.c");
}

@build
BuildTarget *libcccc(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    BuildTarget *t  = DynamicLib(ctx, "cccc"); // -> lib/libcccc.{dylib,so}
    add_cccc_sources(ctx, t);
    ExcludeSource(t, "src/cccc/main.c");       // no main() in a shared library
    add_cccc_flags(ctx, t, bt);
    AddCFlag(t, "-fPIC");
    return t;
}

// ---- release build mode ---------------------------------------------
// -O2 -g -DNDEBUG, as a first-class target rather than an ad-hoc flag
// override -- what tools/release.sh builds and packages. Output is named
// cccc-release (not cccc) so it never collides with a debug build sitting in
// the same out_dir.

@build
BuildTarget *release(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_cccc_exe_named_opt(ctx, bt, "cccc-release", "-O2", true);
}

// ---- suite tests -----------------------------------------------------------
// One RunCustom per tests/suites/test_*.c, so `-j=N` runs suites in
// parallel and `-k` reports every failing suite. A suite's
// flags come from a `// CCCC_FLAGS:` line in its leading comment block
// (default `--testing`); `// CCCC_NATIVE_SKIP: <reason>` leaves it out of the
// native build pass.

static int suite_header_value(const char *path, const char *key, char *out,
                              size_t cap) {
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char   line[512];
    size_t klen  = strlen(key);
    int    found = 0;
    for (int i = 0; i < 40 && !found && fgets(line, sizeof(line), f); i++) {
        const char *p = line;
        if (strncmp(p, "//", 2) != 0)
            continue;
        p += 2;
        while (*p == ' ')
            p++;
        if (strncmp(p, key, klen) != 0 || p[klen] != ':')
            continue;
        p += klen + 1;
        while (*p == ' ')
            p++;
        snprintf(out, cap, "%s", p);
        out[strcspn(out, "\n")] = '\0';
        found                   = 1;
    }
    fclose(f);
    return found;
}

// Every suite runs under `cccc --testing`; the header's `--testing` is dropped and native adds
// `--native`.
static void suite_command(char *cmd, size_t cap, const char *cccc_path,
                          const char *flags, const char *file, int native) {
    int  n = snprintf(cmd, cap, "env CCCC_NO_CONFIG=1 \"%s\" --testing -I./include%s",
                      cccc_path, native ? " --native" : "");
    char copy[1100];
    snprintf(copy, sizeof(copy), "%s", flags);
    for (char *tok = strtok(copy, " \t"); tok; tok = strtok(NULL, " \t"))
        if (strcmp(tok, "--testing") != 0)
            n += snprintf(cmd + n, cap - n, " %s", tok);
    snprintf(cmd + n, cap - n, " %s", file);
}

// `timeout` caps each suite step (0 = no cap), so one wedged suite fails in
// minutes instead of stalling the whole target.
static BuildTarget *suite_tests_timed(Builder *ctx, BuildTarget *cccc,
                                      const char *prefix, int native,
                                      int timeout) {
    if (!native && timeout <= 0)
        return TestStepWith(ctx, cccc, prefix, "tests/suites/test_*.c",
                            "-I./include");
    char agg_name[64];
    snprintf(agg_name, sizeof(agg_name), "%s", prefix);
    BuildTarget *agg   = RunCustom(ctx, agg_name, "true");
    const char **files = GlobFiles(ctx, "tests/suites/test_*.c");
    for (int i = 0; files[i]; i++) {
        const char *base = strrchr(files[i], '/');
        base             = base ? base + 1 : files[i];
        char reason[256], flags[256];
        if (native && suite_header_value(files[i], "CCCC_NATIVE_SKIP", reason,
                                         sizeof(reason)))
            continue;
        if (!suite_header_value(files[i], "CCCC_FLAGS", flags, sizeof(flags)))
            snprintf(flags, sizeof(flags), "--testing");
        char cmd[1024], name[160];
        suite_command(cmd, sizeof(cmd), TargetOutput(cccc), flags, files[i],
                      native);
        snprintf(name, sizeof(name), "%s-%s", prefix, base);
        BuildTarget *step = RunCustom(ctx, name, cmd);
        if (timeout > 0)
            StepTimeout(step, timeout);
        DependsOn(step, cccc);
        DependsOn(agg, step);
    }
    return agg;
}

static BuildTarget *suite_tests(Builder *ctx, BuildTarget *cccc,
                                const char *prefix, int native) {
    return suite_tests_timed(ctx, cccc, prefix, native, 0);
}

// Both passes.
static BuildTarget *make_test_step_timed(Builder *ctx, BuildTarget *cccc,
                                         const char *prefix, int timeout) {
    char name[64];
    snprintf(name, sizeof(name), "%s-vm", prefix);
    BuildTarget *vm = suite_tests_timed(ctx, cccc, name, 0, timeout);
    snprintf(name, sizeof(name), "%s-native", prefix);
    BuildTarget *nat = suite_tests_timed(ctx, cccc, name, 1, timeout);
    BuildTarget *all = RunCustom(ctx, prefix, "true");
    DependsOn(all, vm);
    DependsOn(all, nat);
    return all;
}

static BuildTarget *make_test_step(Builder *ctx, BuildTarget *cccc,
                                   const char *prefix) {
    return make_test_step_timed(ctx, cccc, prefix, 0);
}

// ---- opt_test_O1 / O2 / O3 ------------------------------------------
// Build cccc at a given host optimization level and run the full suite
// against it. Not shipped -- these exist purely to catch UB the interpreter
// gets away with at -O0 (aliasing, uninitialized reads, signed overflow)
// that only misbehaves once the host compiler starts optimizing across it.

static BuildTarget *make_opt_test(Builder *ctx, const char *level,
                                  const char *opt_flag) {
    BuildTarget *bt = make_libbacktrace(ctx);
    char         exe_name[32];
    snprintf(exe_name, sizeof(exe_name), "cccc-opt-%s", level);
    BuildTarget *cccc =
        make_cccc_exe_named_opt(ctx, bt, exe_name, opt_flag, false);
    char step_name[32];
    snprintf(step_name, sizeof(step_name), "opt-test-%s", level);
    return make_test_step(ctx, cccc, step_name);
}

@build
BuildTarget *opt_test_O1(Builder *ctx) {
    return make_opt_test(ctx, "O1", "-O1");
}

@build
BuildTarget *opt_test_O2(Builder *ctx) {
    return make_opt_test(ctx, "O2", "-O2");
}

@build
BuildTarget *opt_test_O3(Builder *ctx) {
    return make_opt_test(ctx, "O3", "-O3");
}

// ---- Sanitizer aggregate (Makefile:217-227) --------------------------------
// No meta-target concept exists in the builder API; a no-op RunCustom that
// DependsOn's the four (three on macOS: msan needs Linux+clang) sanitizer
// targets is the cheapest correct shape.

@build
BuildTarget *sanitizers(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *asan = make_sanitizer_variant(ctx, bt, "cccc-asan",
                                               "-fsanitize=address,undefined");
    BuildTarget *ubsan =
        make_sanitizer_variant(ctx, bt, "cccc-ubsan", UBSAN_FLAG);
    BuildTarget *tsan =
        make_sanitizer_variant(ctx, bt, "cccc-tsan", "-fsanitize=thread");
    BuildTarget *step = RunCustom(ctx, "sanitizers", "true");
    DependsOn(step, asan);
    DependsOn(step, ubsan);
    DependsOn(step, tsan);
    if (strcmp(BuildHost(ctx), "linux") == 0)
        DependsOn(step, make_sanitizer_variant(ctx, bt, "cccc-msan",
                                               "-fsanitize=memory"));
    return step;
}

// ---- clean (Makefile:613-618) ----------------------------------------------
// All build.c-produced artifacts live under out_dir (build/ by default), so
// deleting it covers everything the Makefile itemizes individually
// (EXE_OUT/LIB_OUT/SAN_OUT/cccc-afl*/cccc-prof/fuzz_harness/host_tests/
// libbacktrace). fuzz/ and profile/*.{prof,txt,json,massif} live outside
// out_dir (shared with the Makefile's own fuzz-* / profile-* targets) so are
// cleaned explicitly too. Deletions run as side effects of calling this
// factory; the returned target is a no-op placeholder for run_graph.

@build
BuildTarget *clean(Builder *ctx) {
    DeleteDir(ctx, BuildOutDir(ctx));
    DeleteDir(ctx, "fuzz/seeds");
    DeleteDir(ctx, "fuzz/out");
    DeleteDir(ctx, "profile/vm-opcodes");
    DeleteDir(ctx, "profile/bench-results");
    DeleteDir(ctx, "profile/perf");
    DeleteFile(ctx, "profile/bench.json");
    DeleteFile(ctx, "profile/cpu.prof");
    DeleteFile(ctx, "profile/mem-leaks.txt");
    DeleteFile(ctx, "profile/mem.massif");
    return RunCustom(ctx, "clean", "true");
}

// ---- host-tests (Makefile:261-279) -----------------------------------
// Links the compiler sources directly into each tests/host/test_*.c,
// bypassing the guest-.c suites, for tests that need
// multiple VirtualMachines or threads in one host process.
//
// Simplification vs the Makefile recipe: the binaries are run as a single
// `&&`-chained RunCustom command (fails fast on the first failure) rather
// than "run every binary, then fail if any of them failed" -- the vendored
// RunCustom shell has no variables or exit-code capture to accumulate a
// fail flag across commands the way the Makefile's `for` loop does.

static void add_host_test_run(char *cmd, size_t cap, BuildTarget *t) {
    size_t len = strlen(cmd);
    snprintf(cmd + len, cap - len, "%senv CCCC_NO_CONFIG=1 %s </dev/null",
             len ? " && " : "", TargetOutput(t));
}

static BuildTarget *make_host_tests(Builder *ctx, BuildTarget *bt,
                                    BuildTarget *cccc) {
    const char **files = GlobFiles(ctx, "tests/host/test_*.c");
    BuildTarget *tests[256];
    int          n = 0;
    char         cmd[16384];
    cmd[0] = '\0';
    for (int i = 0; files[i] && n < 255; i++) {
        const char *path  = files[i];
        const char *slash = strrchr(path, '/');
        const char *base  = slash ? slash + 1 : path;
        char        name[128];
        snprintf(name, sizeof(name), "host_%s", base);
        size_t nlen = strlen(name);
        if (nlen > 2 && strcmp(name + nlen - 2, ".c") == 0)
            name[nlen - 2] = '\0';

        BuildTarget *t = Executable(ctx, name);
        SetOutput(t, name);
        AddSource(t, path);
        add_cccc_sources(ctx, t);
        ExcludeSource(t, "src/cccc/main.c");
        add_cccc_flags(ctx, t, bt);
        add_host_test_run(cmd, sizeof cmd, t);
        tests[n++] = t;

        // Those have the comptime engine; a host may link the core alone.
        if (!strncmp(base, "test_embed_", 11)) {
            strcat(name, "_core");
            t = Executable(ctx, name);
            SetOutput(t, name);
            AddSource(t, path);
            LinkWith(t, make_core_lib(ctx, bt, "-O0", false, NULL, false));
            add_cccc_flags(ctx, t, bt);
            add_host_test_run(cmd, sizeof cmd, t);
            tests[n++] = t;
        }
    }
    if (n == 0) {
        fprintf(stderr,
                "build: host_tests found no tests/host/test_*.c files\n");
        return RunCustom(ctx, "host-tests", "true");
    }
    BuildTarget *step = RunCustom(ctx, "host-tests", cmd);
    for (int i = 0; i < n; i++)
        DependsOn(step, tests[i]);
    // test_watch_cli runs build/cccc.
    DependsOn(step, cccc);
    return step;
}

@build
BuildTarget *host_tests(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_host_tests(ctx, bt, make_cccc_exe_named(ctx, bt, "cccc"));
}

// ---- test / test-vm / test-native --

// The suites in both passes, plus the host tests.
@build
BuildTarget *test(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    BuildTarget *all  = make_test_step(ctx, cccc, "test");
    DependsOn(all, make_host_tests(ctx, bt, cccc));
    return all;
}

// The suites against the -O2 release binary, and against the MSan build
// (Linux + clang only).
@build
BuildTarget *test_release(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_step(
        ctx, make_cccc_exe_named_opt(ctx, bt, "cccc-release", "-O2", true),
        "test-release");
}

// "overflow, format -- reason" as " --safety=-overflow,-format".
static void safety_off_option(const char *off, char *out, size_t cap) {
    int         n   = 0;
    const char *end = strstr(off, "--");
    char        copy[256];
    snprintf(copy, sizeof(copy), "%.*s", end ? (int)(end - off) : 255, off);
    for (char *tok = strtok(copy, ", \t"); tok; tok = strtok(NULL, ", \t"))
        n += snprintf(out + n, cap - n, "%s-%s", n ? "," : " --safety=", tok);
}

// Every suite in the VM with -3 added. A suite that misbehaves on purpose names
// the detectors to leave off: `// CCCC_SAFETY_OFF: overflow -- <reason>`.
static BuildTarget *make_test_safety(Builder *ctx, BuildTarget *cccc) {
    BuildTarget *agg   = RunCustom(ctx, "test-safety", "true");
    const char **files = GlobFiles(ctx, "tests/suites/test_*.c");
    for (int i = 0; files[i]; i++) {
        char flags[256], off[256], added[768] = "", cmd[1536], name[160];
        if (!suite_header_value(files[i], "CCCC_FLAGS", flags, sizeof(flags)))
            flags[0] = '\0';
        if (suite_header_value(files[i], "CCCC_SAFETY_OFF", off, sizeof(off)))
            safety_off_option(off, added, sizeof(added));
        char all[1100];
        snprintf(all, sizeof(all), "%s -3%s", flags, added);
        suite_command(cmd, sizeof(cmd), TargetOutput(cccc), all, files[i], 0);
        const char *base = strrchr(files[i], '/');
        snprintf(name, sizeof(name), "test-safety-%s", base ? base + 1 : files[i]);
        BuildTarget *step = RunCustom(ctx, name, cmd);
        StepTimeout(step, 300);
        DependsOn(step, cccc);
        DependsOn(agg, step);
    }
    return agg;
}

@build
BuildTarget *test_safety(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_safety(ctx, make_cccc_exe_named(ctx, bt, "cccc"));
}

@build
BuildTarget *test_msan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_step(
        ctx, make_sanitizer_variant(ctx, bt, "cccc-msan", "-fsanitize=memory"),
        "test-msan");
}

@build
BuildTarget *test_ubsan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_step(
        ctx,
        make_sanitizer_variant(ctx, bt, "cccc-ubsan", UBSAN_FLAG),
        "test-ubsan");
}

@build
BuildTarget *test_asan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_step(
        ctx,
        make_sanitizer_variant(ctx, bt, "cccc-asan",
                               "-fsanitize=address,undefined"),
        "test-asan");
}

@build
BuildTarget *test_tsan(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_test_step_timed(
        ctx, make_sanitizer_variant(ctx, bt, "cccc-tsan", "-fsanitize=thread"),
        "test-tsan", TSAN_SUITE_TIMEOUT);
}

@build
BuildTarget *test_vm(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    return suite_tests(ctx, cccc, "test-vm", 0);
}

@build
BuildTarget *test_native(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    return suite_tests(ctx, cccc, "test-native", 1);
}

// ---- fuzz_replay -----------------------------------------------------------
// Replays tests/fuzz/corpus/*.c through the built cccc (compile-only).

@build
BuildTarget *fuzz_replay(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    char         cmd[512];
    snprintf(cmd, sizeof(cmd), "python3 tools/fuzz_replay.py --binary %s",
             TargetOutput(cccc));
    BuildTarget *step = RunCustom(ctx, "fuzz-replay", cmd);
    DependsOn(step, cccc);
    return step;
}

// ---- difftest --------------------------------------------------------------
// Random programs in the VM, built natively and built by the host compilers
// directly: about a minute. tools/difftest.py takes more seeds.

@build
BuildTarget *difftest(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    char         cmd[512];
    snprintf(cmd, sizeof(cmd), "python3 tools/difftest.py --binary %s",
             TargetOutput(cccc));
    BuildTarget *step = RunCustom(ctx, "difftest", cmd);
    DependsOn(step, cccc);
    return step;
}

// ---- cbmc_proofs -----------------------------------------------------------
// Proves the integer logic of the core (docs/proofs.md). The slow proofs are
// split into parts.

@build
BuildTarget *cbmc_proofs(Builder *ctx) {
#define FOLD                                                                   \
    " --unwind 4 --unwindset main.0:1,check_casts.0:17,check_casts.1:17,"      \
    "check_unary.0:12,check_binary.0:16,check_binary.1:12"
#define PEEP " --unwind 8 --unwindset main.0:420"
    static const struct {
        const char *name, *args;
        int         parts;
    } proofs[] = {
        {"peep_ranges", "peep_ranges --unwind 40", 1},
        {"peep_simple", "peep_folding --z3" PEEP, 6},
        {"peep_multiply", "peep_folding -DMULTIPLY -DOPERAND_BITS=8" PEEP, 4},
        {"codegen_casts", "codegen_folding -DCHECK=check_casts" FOLD, 4},
        {"codegen_unary", "codegen_folding -DCHECK=check_unary" FOLD, 1},
        {"codegen_simple", "codegen_folding -DCHECK=check_simple" FOLD, 4},
        {"codegen_multiply", "codegen_folding -DCHECK=check_multiply --z3" FOLD, 1},
        {"codegen_divide",
         "codegen_folding -DCHECK=check_divide -DOPERAND_BITS=8 --z3" FOLD, 4},
        {"parse_casts", "parse_folding -DCHECK=check_casts" FOLD, 4},
        {"parse_unary", "parse_folding -DCHECK=check_unary" FOLD, 1},
        {"parse_simple", "parse_folding -DCHECK=check_simple" FOLD, 4},
        {"parse_multiply", "parse_folding -DCHECK=check_multiply --z3" FOLD, 1},
        {"parse_divide",
         "parse_folding -DCHECK=check_divide -DOPERAND_BITS=8 --z3" FOLD, 4},
    };
#undef FOLD
#undef PEEP
    BuildTarget *all = RunCustom(ctx, "cbmc_proofs", "true");
    for (int i = 0; i < (int)(sizeof(proofs) / sizeof(proofs[0])); i++)
        for (int part = 0; part < proofs[i].parts; part++) {
            char name[64], cmd[512];
            snprintf(name, sizeof(name), "cbmc_proofs-%s-%d", proofs[i].name, part);
            snprintf(cmd, sizeof(cmd),
                     "sh tests/cbmc/prove.sh %s -DSHARDS=%d -DSHARD=%d",
                     proofs[i].args, proofs[i].parts, part);
            DependsOn(all, RunCustom(ctx, name, cmd));
        }
    return all;
}

// ---- test_smoke ------------------------------------------------------------
// Multi-step checks of the -m / --lowered / native build output that a single
// testcheck run cannot express (host compiler argv, artifacts written or not,
// linking generated output): one tests/smoke/*.sh script per step, each given
// the cccc binary.

static BuildTarget *make_smoke(Builder *ctx, BuildTarget *cccc) {
    BuildTarget *agg   = RunCustom(ctx, "smoke", "true");
    const char **files = GlobFiles(ctx, "tests/smoke/*.sh");
    for (int i = 0; files[i]; i++) {
        if (strstr(files[i], "/lib.sh"))
            continue;
        const char *base = strrchr(files[i], '/');
        base             = base ? base + 1 : files[i];
        char cmd[512], name[160];
        snprintf(cmd, sizeof(cmd), "sh \"%s\" \"%s\"", files[i],
                 TargetOutput(cccc));
        snprintf(name, sizeof(name), "smoke-%s", base);
        BuildTarget *step = RunCustom(ctx, name, cmd);
        DependsOn(step, cccc);
        DependsOn(agg, step);
    }
    return agg;
}

@build
BuildTarget *test_smoke(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_smoke(ctx, make_cccc_exe_named(ctx, bt, "cccc"));
}

// ---- area tests ------------------------------------------------------------
// The loose tests (tests/test_*.c, tests/macros/test_*.c) are secondary to the
// suites: grouped by filename prefix, and run when work touches that area.
// Each file's leading comment block says how it is checked; see
// tools/testcheck.py. `test_extra` runs every group.

typedef struct {
    const char *target;
    const char *prefixes; // space-separated filename prefixes
} Area;

static const Area AREAS[] = {
    {"test_warnings", "test_warning_"},
    {"test_serialize", "test_serialize_ test_native_"},
    {"test_build_mode", "test_build_"},
    {"test_macros", NULL}, // tests/macros/
    {"test_misc", NULL},   // everything else
};
#define NAREAS ((int)(sizeof(AREAS) / sizeof(AREAS[0])))

static int area_of(const char *path) {
    if (strstr(path, "tests/macros/"))
        return NAREAS - 2;
    const char *base = strrchr(path, '/');
    base             = base ? base + 1 : path;
    for (int i = 0; i < NAREAS - 2; i++) {
        char copy[256];
        snprintf(copy, sizeof(copy), "%s", AREAS[i].prefixes);
        for (char *p = strtok(copy, " "); p; p = strtok(NULL, " "))
            if (strncmp(base, p, strlen(p)) == 0)
                return i;
    }
    return NAREAS - 1;
}

#define TESTCHECK "python3 tools/testcheck.py"

// Which pass `testcheck` makes: the default, --native, --leaks or --asan.
enum { LOOSE_VM, LOOSE_NATIVE, LOOSE_LEAKS, LOOSE_ASAN };

// Caps a leak-checked file, so a stall costs seconds instead of testcheck's
// 600s default. A valgrind leak pass is legitimately 10-50x slower than a
// plain run, so only the macOS tool gets a short cap.
static int leak_timeout(Builder *ctx) {
    return strcmp(BuildHost(ctx), "darwin") == 0 ? 180 : 600;
}

// testcheck spends the timeout twice over, once on the functional run and
// again on the leak pass.
static int leak_step_timeout(Builder *ctx) {
    return 2 * leak_timeout(ctx) + 30;
}

static BuildTarget *area_tests_with(Builder *ctx, BuildTarget *cccc,
                                    int area, int mode) {
    char agg_name[64];
    snprintf(agg_name, sizeof(agg_name), "%s%s",
             mode == LOOSE_NATIVE  ? "native-loose-"
             : mode == LOOSE_LEAKS ? "leaks-"
             : mode == LOOSE_ASAN  ? "asan-"
                                   : "",
             AREAS[area].target);
    BuildTarget *agg     = RunCustom(ctx, agg_name, "true");
    const char  *globs[] = {"tests/test_*.c", "tests/macros/test_*.c"};
    for (int g = 0; g < 2; g++) {
        const char **files = GlobFiles(ctx, globs[g]);
        for (int i = 0; files[i]; i++) {
            if (area_of(files[i]) != area)
                continue;
            const char *base = strrchr(files[i], '/');
            base             = base ? base + 1 : files[i];
            char cmd[1024], name[192], modeflag[64] = "";
            if (mode == LOOSE_NATIVE)
                snprintf(modeflag, sizeof(modeflag), " --native");
            else if (mode == LOOSE_LEAKS)
                snprintf(modeflag, sizeof(modeflag), " --leaks --timeout %d",
                         leak_timeout(ctx));
            else if (mode == LOOSE_ASAN)
                snprintf(modeflag, sizeof(modeflag), " --asan");
            snprintf(cmd, sizeof(cmd), "%s%s \"%s\" %s", TESTCHECK,
                     modeflag, TargetOutput(cccc), files[i]);
            snprintf(name, sizeof(name), "%s-%s", agg_name, base);
            BuildTarget *step = RunCustom(ctx, name, cmd);
            AddInput(step, "tools/testcheck.py");
            if (mode == LOOSE_LEAKS)
                StepTimeout(step, leak_step_timeout(ctx));
            DependsOn(step, cccc);
            DependsOn(agg, step);
        }
    }
    return agg;
}

static BuildTarget *area_tests(Builder *ctx, int area) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    return area_tests_with(ctx, cccc, area, LOOSE_VM);
}

// Every area's loose tests built and run with native build.
static BuildTarget *native_loose_tests(Builder *ctx, BuildTarget *cccc) {
    BuildTarget *all = RunCustom(ctx, "test-native-loose", "true");
    for (int i = 0; i < NAREAS; i++)
        DependsOn(all, area_tests_with(ctx, cccc, i, LOOSE_NATIVE));
    return all;
}

@build
BuildTarget *test_warnings(Builder *ctx) {
    return area_tests(ctx, 0);
}

@build
BuildTarget *test_serialize(Builder *ctx) {
    return area_tests(ctx, 1);
}

@build
BuildTarget *test_build_mode(Builder *ctx) {
    return area_tests(ctx, 2);
}

@build
BuildTarget *test_macros(Builder *ctx) {
    return area_tests(ctx, 3);
}

@build
BuildTarget *test_misc(Builder *ctx) {
    return area_tests(ctx, 4);
}

@build
BuildTarget *test_extra(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    BuildTarget *all  = RunCustom(ctx, "test-extra", "true");
    for (int i = 0; i < NAREAS; i++)
        DependsOn(all, area_tests_with(ctx, cccc, i, LOOSE_VM));
    DependsOn(all, native_loose_tests(ctx, cccc));
    DependsOn(all, make_smoke(ctx, cccc));
    DependsOn(all, make_test_safety(ctx, cccc));
    return all;
}

// ---- test_leaks ------------------------------------------------------------
// Every suite and loose test under `leaks -atExit` (macOS) or valgrind. Only
// cccc's own process is checked, not the children a --testing run forks; see
// tools/testcheck.py. On macOS the binary is `cccc_leaks`; every file in the
// pass runs against it.

static BuildTarget *leak_suite_tests(Builder *ctx, BuildTarget *cccc) {
    BuildTarget *agg   = RunCustom(ctx, "leaks-suites", "true");
    const char **files = GlobFiles(ctx, "tests/suites/test_*.c");
    for (int i = 0; files[i]; i++) {
        const char *base = strrchr(files[i], '/');
        base             = base ? base + 1 : files[i];
        char cmd[1024], name[160];
        snprintf(cmd, sizeof(cmd),
                 "%s --leaks --suite --timeout %d \"%s\" %s", TESTCHECK,
                 leak_timeout(ctx), TargetOutput(cccc), files[i]);
        snprintf(name, sizeof(name), "leaks-suites-%s", base);
        BuildTarget *step = RunCustom(ctx, name, cmd);
        AddInput(step, "tools/testcheck.py");
        StepTimeout(step, leak_step_timeout(ctx));
        DependsOn(step, cccc);
        DependsOn(agg, step);
    }
    return agg;
}

@build
BuildTarget *test_leaks(Builder *ctx) {
    const char *tool =
        strcmp(BuildHost(ctx), "darwin") == 0 ? "leaks" : "valgrind";
    if (!HaveTool(ctx, tool)) {
        fprintf(stderr, "build: test_leaks needs %s\n", tool);
        return RunCustom(ctx, "test-leaks", "true");
    }
    bool         darwin = strcmp(BuildHost(ctx), "darwin") == 0;
    BuildTarget *bt     = make_libbacktrace(ctx);
    BuildTarget *cccc =
        make_cccc_exe_named(ctx, bt, darwin ? "cccc_leaks" : "cccc");
    BuildTarget *all = RunCustom(ctx, "test-leaks", "true");
    DependsOn(all, leak_suite_tests(ctx, cccc));
    for (int i = 0; i < NAREAS; i++)
        DependsOn(all, area_tests_with(ctx, cccc, i, LOOSE_LEAKS));
    return all;
}

// The loose tests against the binary test_asan runs the suites with.
@build
BuildTarget *test_asan_loose(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_sanitizer_variant(ctx, bt, "cccc-asan",
                                               "-fsanitize=address,undefined");
    BuildTarget *all  = RunCustom(ctx, "test-asan-loose", "true");
    for (int i = 0; i < NAREAS; i++)
        DependsOn(all, area_tests_with(ctx, cccc, i, LOOSE_ASAN));
    return all;
}

@build
BuildTarget *test_native_loose(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    return native_loose_tests(ctx, cccc);
}

// Doxygen HTML API docs for the public headers.
// Needs no cccc binary, but doxygen is an external dependency, so it's guarded with
// HaveTool the way bench() guards on hyperfine. Output is gitignored
// (build/docs/) and never committed; not part of the default target so the
// default build stays dependency-free.
@build
BuildTarget *docs(Builder *ctx) {
    if (!HaveTool(ctx, "doxygen")) {
        fprintf(
            stderr,
            "build: docs requires doxygen (not found in PATH) — "
            "install it (e.g. brew install doxygen / apt install doxygen)\n");
        return RunCustom(ctx, "docs", "false");
    }
    BuildTarget *step =
        RunCustom(ctx, "docs", "mkdir -p build/docs && doxygen Doxyfile");
    AddInput(step, "Doxyfile");
    AddInput(step, "include/cccc/building.h");
    AddInput(step, "include/cccc/reflection.h");
    AddInput(step, "include/cccc/testing.h");
    AddInput(step, "include/cccc/driver.h");
    AddInput(step, "include/cccc/checked.h");
    AddInput(step, "include/cccc/borrow.h");
    AddInput(step, "include/cccc/ownership.h");
    AddInput(step, "include/cccc/safec.h");
    AddInput(step, "include/cccc/methods.h");
    AddInput(step, "include/cccc/arguments.h");
    AddInput(step, "include/cccc/constructors.h");
    AddInput(step, "include/cccc/new.h");
    AddInput(step, "include/cccc/derive.h");
    AddInput(step, "include/cccc/derive/equality.h");
    AddInput(step, "include/cccc/derive/compare.h");
    AddInput(step, "include/cccc/derive/dump.h");
    AddInput(step, "include/cccc/derive/lifecycle.h");
    AddInput(step, "include/cccc/derive/json.h");
    AddInput(step, "include/cccc/derive/binary.h");
    AddInput(step, "include/cccc/derive/text.h");
    AddInput(step, "include/cccc/derive/enum.h");
    AddInput(step, "include/cccc/derive/accessors.h");
    AddInput(step, "include/cccc/derive/flags.h");
    AddInput(step, "include/cccc/derive/validate.h");
    AddInput(step, "include/cccc/operators.h");
    AddInput(step, "src/core/cccc.h");
    AddInput(step, "include/cccc/comptime/handles.h");
    AddInput(step, "include/cccc/comptime/tokens.h");
    AddInput(step, "include/cccc/comptime/diag.h");
    AddInput(step, "include/cccc/comptime/types.h");
    AddInput(step, "include/cccc/comptime/ast.h");
    AddInput(step, "include/cccc/comptime/gen.h");
    AddInput(step, "include/cccc/comptime/macro.h");
    AddInput(step, "docs/doxygen/mainpage.dox");
    DeclareOutput(step, "build/docs/html/index.html");
    return step;
}

// ---- bench-compare{,-quick,-json} (Makefile:551-564) -----------------------

static BuildTarget *make_bench_compare(Builder *ctx, const char *name,
                                       const char *pyflags) {
    BuildTarget *cccc = release(ctx);
    char         cmd[512];
    snprintf(cmd, sizeof(cmd), "python3 tools/bench.py --cccc %s %s",
             TargetOutput(cccc), pyflags);
    BuildTarget *step = RunCustom(ctx, name, cmd);
    DependsOn(step, cccc);
    return step;
}

@build
BuildTarget *bench_compare(Builder *ctx) {
    return make_bench_compare(ctx, "bench-compare", "--runs 3 --warmup 1");
}

@build
BuildTarget *bench_compare_quick(Builder *ctx) {
    return make_bench_compare(ctx, "bench-compare-quick",
                              "--runs 2 --warmup 1");
}

@build
BuildTarget *bench_compare_json(Builder *ctx) {
    return make_bench_compare(ctx, "bench-compare-json",
                              "--format json --runs 3 --warmup 1");
}

// ---- profile-cpu / profile-mem (Makefile:566-599) --------------------------

@build
BuildTarget *profile_cpu(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    BuildTarget *t  = Executable(ctx, "cccc-prof");
    SetOutput(t, "cccc-prof");
    add_cccc_sources(ctx, t);
    add_cccc_flags(ctx, t, bt);
    if (strcmp(BuildHost(ctx), "darwin") == 0)
        AddLibPath(t, "/opt/homebrew/lib");
    AddLib(t, "profiler");
    // The vendored RunCustom shell has no `VAR=value cmd` env-prefix syntax
    // (a real POSIX shell feature; ours doesn't parse it), so `env` does the
    // env-var assignment instead -- `env VAR=value cmd args...` is a single
    // argv[0]="env" invocation the shell's plain command parser handles fine.
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "mkdir -p profile && env CPUPROFILE=profile/cpu.prof %s "
             "run -I./include tests/benchmarks/mandelbrot.c || true",
             TargetOutput(t));
    BuildTarget *step = RunCustom(ctx, "profile-cpu", cmd);
    DependsOn(step, t);
    return step;
}

@build
BuildTarget *profile_mem(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    char         cmd[512];
    if (strcmp(BuildHost(ctx), "darwin") == 0)
        snprintf(cmd, sizeof(cmd),
                 "mkdir -p profile && leaks -atExit -- %s run -I./include "
                 "tests/benchmarks/mandelbrot.c "
                 "> profile/mem-leaks.txt 2>&1 || true",
                 TargetOutput(cccc));
    else
        snprintf(cmd, sizeof(cmd),
                 "mkdir -p profile && valgrind --tool=massif "
                 "--massif-out-file=profile/mem.massif "
                 "%s run -I./include tests/benchmarks/mandelbrot.c || true",
                 TargetOutput(cccc));
    BuildTarget *step = RunCustom(ctx, "profile-mem", cmd);
    DependsOn(step, cccc);
    return step;
}

// ---- dsym (Makefile:608-617, macOS-only) -----------------------------------

@build
BuildTarget *dsym(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    BuildTarget *step;
    if (strcmp(BuildHost(ctx), "darwin") == 0) {
        char cmd[512];
        snprintf(cmd, sizeof(cmd), "dsymutil %s", TargetOutput(cccc));
        step = RunCustom(ctx, "dsym", cmd);
    } else {
        step = RunCustom(ctx, "dsym",
                         "echo 'dsym: no-op on this platform (DWARF is already "
                         "in the ELF)'");
    }
    DependsOn(step, cccc);
    return step;
}

// ---- afl / afl-asan (Makefile:229-252) -------------------------------------
// AFL++ compiler wrappers are found via FindTool (subject to
// --tool-allow) rather than PATH-searched by the shell directly, so
// the tool-allowlist gate that already governs HaveTool/PkgConfig/
// CaptureCommand applies here too.

static const char *find_afl_cc(Builder *ctx) {
    const char *cc = FindTool(ctx, "afl-clang-fast");
    if (cc)
        return cc;
    return FindTool(ctx, "afl-clang");
}

@build
BuildTarget *afl(Builder *ctx) {
    const char *afl_cc = find_afl_cc(ctx);
    if (!afl_cc) {
        fprintf(stderr, "build: afl requires afl-clang-fast or afl-clang "
                        "(AFL++ not found)\n");
        return RunCustom(ctx, "afl", "false");
    }
    BuildTarget *bt = make_libbacktrace(ctx);
    BuildTarget *t  = Executable(ctx, "cccc-afl");
    SetOutput(t, "cccc-afl");
    add_cccc_sources(ctx, t);
    add_cccc_flags(ctx, t, bt);
    SetToolchain(t, afl_cc);
    return t;
}

@build
BuildTarget *afl_asan(Builder *ctx) {
    const char *afl_cc = find_afl_cc(ctx);
    if (!afl_cc) {
        fprintf(stderr, "build: afl-asan requires afl-clang-fast or afl-clang "
                        "(AFL++ not found)\n");
        return RunCustom(ctx, "afl-asan", "false");
    }
    BuildTarget *bt = make_libbacktrace(ctx);
    BuildTarget *t  = Executable(ctx, "cccc-afl-asan");
    SetOutput(t, "cccc-afl-asan");
    add_cccc_sources(ctx, t);
    add_cccc_flags(ctx, t, bt);
    SetToolchain(t, afl_cc);
    SetTargetEnv(t, "AFL_USE_ASAN", "1");
    return t;
}

// regression guard: reusing the same --cache across two DIFFERENT
// COMPILER FAMILIES (not architectures) must not serve the wrong family's
// objects to the link step off the Level 1 mtime fast path. Builds
// tests/test_build_cache.c into a shared --cache dir three times --
// default compiler, same compiler again (must cache-hit), then
// --cc=<other family> (must NOT cache-hit, i.e. must actually
// recompile) -- via a single freshly-built "cccc" so the smoke isn't at the
// mercy of a possibly-stale repo-root ./cccc. Skips cleanly (not a failure)
// if only one compiler family is reachable on PATH.
@build
BuildTarget *build_cache_toolchain_smoke(Builder *ctx) {
    const char *other_cc = CaptureCommand(
        ctx, "sh -c 'if cc --version 2>/dev/null | grep -qi clang; then "
             "command -v gcc-16 || command -v gcc-15 || command -v gcc-14 "
             "|| command -v gcc-13 || command -v gcc; "
             "else command -v clang; fi'");
    if (!other_cc || !*other_cc) {
        fprintf(stderr, "build: build_cache_toolchain_smoke skipped (only "
                        "one compiler family on PATH)\n");
        return RunCustom(ctx, "build-cache-toolchain-smoke", "true");
    }

    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");

    // The vendored RunCustom shell (build_shell.c) has no `!`/`$?` -- so
    // "did NOT cache-hit" is checked positively instead: a real recompile
    // under the other compiler prints that compiler's own path in its
    // command line (the vendored shell's "(cached)"/"(up to date)" lines
    // never do), so grep FOR other_cc rather than grep -v/! for "(cached)".
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "rm -rf build/build_cache_toolchain_smoke && "
             "%s build -I./include tests/test_build_cache.c "
             "--out-dir=build/build_cache_toolchain_smoke --cache "
             ">/dev/null && "
             "%s build -I./include tests/test_build_cache.c "
             "--out-dir=build/build_cache_toolchain_smoke --cache "
             "| grep -q '(cached)' && "
             "%s build -I./include tests/test_build_cache.c "
             "--out-dir=build/build_cache_toolchain_smoke --cache "
             "--cc=%s | grep -q -- '%s' && "
             "rm -rf build/build_cache_toolchain_smoke && "
             "echo 'build-cache-toolchain-smoke: OK'",
             TargetOutput(cccc), TargetOutput(cccc), TargetOutput(cccc),
             other_cc, other_cc);
    BuildTarget *step = RunCustom(ctx, "build-cache-toolchain-smoke", cmd);
    DependsOn(step, cccc);
    return step;
}

// ---- Linux via Colima (Makefile:458-556) -----------------------------------
// TODO(#387): the container runs need --init, or killed children are not reaped.
// Orchestration around `colima -p <profile> nerdctl -- run ...`, run from
// the host (these do not build anything themselves -- the container image
// already has its own toolchain, built from the repo's own Dockerfile).
// splits the previous single-shot linux_amd64_test/linux_aarch64_test
// into the Makefile's staged -build/-smoke/-test workflow, plus the MSan
// in-container test target. The smoke recipe needs $(...) substitution and
// $? capture, which the vendored build shell doesn't support, so the
// container recipes are delegated to real shell scripts
// (tools/linux_container_smoke.sh, tools/linux_amd64_test.sh,
// tools/linux_amd64_msan_test.sh) rather than inlined into RunCustom strings.

@build
BuildTarget *linux_amd64_build(Builder *ctx) {
    return RunCustom(
        ctx, "linux-amd64-build",
        "colima -p cccc-linux-amd64 nerdctl -- build --platform linux/amd64 "
        "-t cccc-linux-amd64 .");
}

@build
BuildTarget *linux_aarch64_build(Builder *ctx) {
    return RunCustom(
        ctx, "linux-aarch64-build",
        "colima -p cccc-linux-arm64 nerdctl -- build --platform linux/arm64 "
        "-t cccc-linux-arm64 .");
}

@build
BuildTarget *linux_amd64_smoke(Builder *ctx) {
    BuildTarget *step = RunCustom(
        ctx, "linux-amd64-smoke",
        "sh tools/linux_container_smoke.sh cccc-linux-amd64 cccc-linux-amd64 "
        "linux/amd64 x86_64 'x86-64|x86_64'");
    DependsOn(step, linux_amd64_build(ctx));
    return step;
}

@build
BuildTarget *linux_aarch64_smoke(Builder *ctx) {
    BuildTarget *step = RunCustom(
        ctx, "linux-aarch64-smoke",
        "sh tools/linux_container_smoke.sh cccc-linux-arm64 cccc-linux-arm64 "
        "linux/arm64 aarch64 'aarch64|arm64'");
    DependsOn(step, linux_aarch64_build(ctx));
    return step;
}

@build
BuildTarget *linux_amd64_test(Builder *ctx) {
    BuildTarget *step = RunCustom(
        ctx, "linux-amd64-test",
        "sh tools/linux_amd64_test.sh cccc-linux-amd64 cccc-linux-amd64 8");
    DependsOn(step, linux_amd64_smoke(ctx));
    return step;
}

@build
BuildTarget *linux_aarch64_test(Builder *ctx) {
    BuildTarget *step = RunCustom(
        ctx, "linux-aarch64-test",
        "colima -p cccc-linux-arm64 nerdctl -- run --rm --platform linux/arm64 "
        "cccc-linux-arm64 timeout 600 ./cccc build build.c "
        "--target=test -j8 -k");
    DependsOn(step, linux_aarch64_smoke(ctx));
    return step;
}

// MSan build + full in-container test run (Makefile:523-526). Expected to
// report failures: an uninstrumented libc/libffi MSan blind spot
// (documented in docs/test-infrastructure.md) accounts for ~262/700 of them
// not a regression on its own, compare against that documented baseline.
@build
BuildTarget *linux_amd64_msan_test(Builder *ctx) {
    BuildTarget *step = RunCustom(ctx, "linux-amd64-msan-test",
                                  "sh tools/linux_amd64_msan_test.sh "
                                  "cccc-linux-amd64 cccc-linux-amd64 8");
    DependsOn(step, linux_amd64_build(ctx));
    return step;
}

@build
BuildTarget *bench(Builder *ctx) {
    BuildTarget *bt   = make_libbacktrace(ctx);
    BuildTarget *cccc = make_cccc_exe_named(ctx, bt, "cccc");
    if (!HaveTool(ctx, "hyperfine")) {
        fprintf(stderr, "build: bench requires hyperfine (not found in PATH) — "
                        "install it (e.g. brew install hyperfine / apt install "
                        "hyperfine)\n");
        return RunCustom(ctx, "bench", "false");
    }
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "mkdir -p profile && hyperfine --warmup 3 --ignore-failure "
             "--export-json profile/bench.json '%s run -I./include "
             "tests/benchmarks/mandelbrot.c'",
             TargetOutput(cccc));
    BuildTarget *step = RunCustom(ctx, "bench", cmd);
    DependsOn(step, cccc);
    return step;
}

// ---- Default target -------------------------------------------------------
// Builds: libbacktrace (vendored) and the final build/cccc executable. All
// other targets are available via --target=NAME.

@build("default")
BuildTarget *cccc(Builder *ctx) {
    BuildTarget *bt = make_libbacktrace(ctx);
    return make_cccc_exe_named(ctx, bt, "cccc");
}
