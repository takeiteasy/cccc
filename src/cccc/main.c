/*
 CCCC: Comprehensive C Compiler Companion

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#include "cccc.h"
#include "bytecode.h"
#include "lang.h"
#include "codegen.h"
#include "vm_runtime.h"
#include "safety.h"
#include "exec.h"
#include "tooling.h"
#include "tooling.h"
#include "comptime_policy.h"
#include "version.h"
#include "config.h"
#include "driver.h"
#include "help.h"
#include "watch.h"
#include "wait_stop.h"
#include "os_sandbox.h"
#include <getopt.h>
#if defined(_WIN32)
#include <io.h>
#define CCCC_ISATTY _isatty
#define CCCC_FILENO _fileno
#else
#include <fnmatch.h>
#include <strings.h> // host <strings.h>, for strcasecmp() in the -l/-L dedup below
#include <unistd.h>
#include <spawn.h>
#include <fcntl.h>
#include <sys/wait.h>
#define CCCC_ISATTY isatty
#define CCCC_FILENO fileno
#endif

// --deps-file=PATH: write a make-style dependency rule naming every
// on-disk file the front end opened -- primary sources, -include files, and
// #includes resolved from disk (embedded standard headers go through
// tokenize_string() and never enter vm->compiler.input_files, so they are
// correctly absent). src/cccc/build.c folds these into a CcccExecutable
// target's cache key the way compile_sources() folds a host cc's -MMD .d file,
// so a header a CcccExecutable #includes invalidates the cached binary without
// a hand-written AddInput(). The rule is one line: `<target>: <path> <path>...`
// with spaces/tabs backslash-escaped, matching what build.c's
// read_dep_prereqs() parses. Duplicate paths (a header included from two
// TUs) are emitted once.
static int write_deps_file(const char *deps_path, const char *target,
                           File **files) {
    FILE *f = fopen(deps_path, "w");
    if (!f) {
        fprintf(stderr, "error: failed to open deps file %s: %s\n", deps_path,
                strerror(errno));
        return 0;
    }
    fputs(target, f);
    fputc(':', f);

    char **seen     = NULL;
    int    seen_len = 0, seen_cap = 0;
    for (int i = 0; files && files[i]; i++) {
        const char *name = files[i]->name;
        if (!name || !*name)
            continue;
        int dup = 0;
        for (int j = 0; j < seen_len; j++)
            if (strcmp(seen[j], name) == 0) {
                dup = 1;
                break;
            }
        if (dup)
            continue;
        if (seen_len == seen_cap) {
            seen_cap = seen_cap ? seen_cap * 2 : 16;
            seen     = realloc(seen, sizeof(char *) * seen_cap);
        }
        seen[seen_len++] = (char *)name;

        fputc(' ', f);
        for (const char *p = name; *p; p++) {
            if (*p == ' ' || *p == '\t' || *p == '\\' || *p == '#')
                fputc('\\', f);
            fputc(*p, f);
        }
    }
    fputc('\n', f);
    free(seen);
    fclose(f);
    return 1;
}

// The #include line for a --prelude[-std] argument. A quoted header found in
// the working directory is named by its full path, so the host compiler finds
// it from wherever the lowered C lands.
static char *forced_include_line(const char *arg, bool system) {
    size_t len    = strlen(arg);
    char   open   = *arg == '<' || *arg == '"' ? *arg : system ? '<' : '"';
    bool   quoted = *arg == '<' || *arg == '"';
    if (quoted && len >= 2) {
        arg++;
        len -= 2;
    }
    char *name = strndup(arg, len);
    char  full[PATH_MAX];
    if (open == '"' && realpath(name, full)) {
        free(name);
        name = strdup(full);
    }
    size_t size = strlen("#include <>") + strlen(name) + 1;
    char  *line = malloc(size);
    snprintf(line, size, open == '<' ? "#include <%s>" : "#include \"%s\"",
             name);
    free(name);
    return line;
}

static void print_version(void) {
    printf("cccc %s", CCCC_RELEASE_VERSION);
    if (CCCC_GIT_DESC[0])
        printf(" (%s)", CCCC_GIT_DESC);
    printf("\n");
#if defined(__aarch64__) || defined(_M_ARM64)
#define CCCC_HOST_ARCH "aarch64"
#elif defined(__x86_64__) || defined(_M_X64)
#define CCCC_HOST_ARCH "x86_64"
#else
#define CCCC_HOST_ARCH "unknown"
#endif
#if defined(__APPLE__)
#define CCCC_HOST_OS "darwin"
#elif defined(__linux__)
#define CCCC_HOST_OS "linux"
#else
#define CCCC_HOST_OS "unknown"
#endif
    printf("host: %s-%s\n", CCCC_HOST_ARCH, CCCC_HOST_OS);
    printf("features:");
#ifdef CCCC_HAS_BACKTRACE
    printf(" backtrace");
#endif
#ifdef CCCC_HAS_DECIMAL
    printf(" decimal");
#endif
#ifdef CCCC_HAS_CURL
    printf(" curl");
#endif
    printf("\n");
}

// Absolute path of the running cccc, which a sandboxed run may exec again.
static char *sandbox_self_path(const char *argv0) {
    char resolved[PATH_MAX];
    if (strchr(argv0, '/'))
        return realpath(argv0, resolved) ? strdup(resolved) : NULL;
    return cccc_path_find_executable(argv0);
}

// Appends the entries of `list` to `*out` (borrowed, not copied).
static void sandbox_collect_reads(const char ***out, int *count,
                                  const char **list, int n) {
    if (n <= 0)
        return;
    *out = realloc(*out, sizeof(**out) * (size_t)(*count + n));
    for (int i = 0; i < n; i++)
        (*out)[(*count)++] = list[i];
}

typedef enum {
    SUB_COMPILE, // no subcommand
    SUB_RUN,
    SUB_DEBUG,
    SUB_BUILD,
    SUB_REPL,
} Subcommand;

static const struct {
    const char *name;
    Subcommand  sub;
} subcommands[] = {
    {"run", SUB_RUN},     {"debug", SUB_DEBUG},
    {"build", SUB_BUILD}, {"repl", SUB_REPL},
};

static Subcommand subcommand_named(const char *word) {
    for (size_t i = 0; i < sizeof subcommands / sizeof *subcommands; i++)
        if (!strcmp(word, subcommands[i].name))
            return subcommands[i].sub;
    return SUB_COMPILE;
}

// Whether the words before `--` ask for --testing (--testing, --testing=X, -t,
// or t inside a short-option bundle).
static bool testing_requested(int argc, const char **argv) {
    for (int i = 1; i < argc && strcmp(argv[i], "--"); i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--testing") || !strncmp(a, "--testing=", 10))
            return true;
        if (a[0] == '-' && a[1] && a[1] != '-') {
            for (const char *c = a + 1; *c; c++) {
                if (*c == 't')
                    return true;
                const char *spec = strchr(cccc_optstring, *c);
                if (spec && spec[1] == ':')
                    break;
            }
        }
        if (cccc_option_takes_value(a))
            i++;
    }
    return false;
}

extern char **environ;

// The argv of the suite run that gates a hot reload (run/debug --testing
// --watch): the command's own words minus the watch options and the program's
// arguments, with the config already folded in.
static char **watch_gate_argv;

static void build_watch_gate_argv(int argc, const char **argv, int end) {
    const char **v = malloc(sizeof *v * (size_t)(argc + 2));
    int          n = 0;
    if (!v)
        error("out of memory");
    v[n++] = argv[0];
    v[n++] = "--no-config";
    for (int i = 1; i < end; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--watch") || !strcmp(a, "--watch-clear") ||
            !strcmp(a, "--watch-restart"))
            continue;
        if (!strncmp(a, "--watch-", 8)) {
            if (!strchr(a, '=') && i + 1 < end)
                i++; // the option's value is the next word
            continue;
        }
        v[n++] = a;
    }
    v[n]            = NULL;
    watch_gate_argv = (char **)v;
}

// Runs the suite for a saved edit; false keeps the reload from applying.
static bool watch_gate(void) {
    char self[PATH_MAX];
    if (!cccc_self_path(self, sizeof self)) {
        fprintf(stderr, "error: watch: cannot find the cccc executable\n");
        return false;
    }
    fflush(NULL);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0); // the program's stdin stays its own
    pid_t pid;
    int   rc = posix_spawn(&pid, self, &fa, NULL, watch_gate_argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    bool ok = false;
    if (rc == 0) {
        int st;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
            ;
        ok = WIFEXITED(st) && WEXITSTATUS(st) == 0;
    }
    if (!ok)
        fprintf(stderr, "watch: tests failed; the running code is unchanged\n");
    return ok;
}

// The command whose options -h lists; set once the command word is known.
static Subcommand usage_sub = SUB_COMPILE;

static void usage(const char *argv0, int exit_code) {
    if (exit_code == 0) {
        cccc_print_help(argv0, (int)usage_sub);
    } else {
        fprintf(stderr, "Try '%s%s%s -h' for the options.\n", argv0,
                usage_sub == SUB_COMPILE ? "" : " ",
                usage_sub == SUB_COMPILE ? "" : subcommands[usage_sub - 1].name);
    }
    exit(exit_code);
}

static void configure_ffi_name_list(VirtualMachine *vm, const char *list,
                                    void (*add)(VirtualMachine *,
                                                const char *)) {
    const char *p = list;
    while (p && *p) {
        while (*p == ',' || isspace((unsigned char)*p))
            p++;
        const char *start = p;
        while (*p && *p != ',')
            p++;
        const char *end = p;
        while (end > start && isspace((unsigned char)end[-1]))
            end--;
        if (end > start) {
            size_t len  = (size_t)(end - start);
            char  *name = malloc(len + 1);
            if (!name)
                error("failed to allocate FFI policy name");
            memcpy(name, start, len);
            name[len] = '\0';
            add(vm, name);
            free(name);
        }
        if (*p == ',')
            p++;
    }
}

static char *find_requested_library(const char *name, const char **paths,
                                    int paths_count) {
    if (!name)
        return NULL;

    if (strchr(name, '/') || strstr(name, ".dylib") || strstr(name, ".so") ||
        strstr(name, ".dll"))
        return strdup(name);

#if defined(_WIN32) || defined(_WIN64)
    const char *prefix = "";
    const char *suffix = ".dll";
#elif defined(__APPLE__)
    const char *prefix = "lib";
    const char *suffix = ".dylib";
#else
    const char *prefix = "lib";
    const char *suffix = ".so";
#endif

    char libname[512];
    snprintf(libname, sizeof(libname), "%s%s%s", prefix, name, suffix);

    for (int i = 0; i < paths_count; i++) {
        char candidate[1024];
        snprintf(candidate, sizeof(candidate), "%s/%s", paths[i], libname);
        if (access(candidate, F_OK) == 0)
            return strdup(candidate);
    }

    return strdup(libname);
}

static int load_requested_libraries(VirtualMachine *vm, const char **libs,
                                    int libs_count, const char **paths,
                                    int paths_count) {
    for (int i = 0; i < libs_count; i++) {
        char *path = find_requested_library(libs[i], paths, paths_count);
        if (!path)
            return -1;
        int rc = cc_dlopen(vm, path);
        free(path);
#if defined(__linux__)
        // Development linker names such as libm.so may be linker scripts that
        // dlopen cannot consume. Fall back to the conventional runtime SONAME.
        if (rc != 0 && !strchr(libs[i], '/') && !strstr(libs[i], ".so")) {
            char soname[512];
            snprintf(soname, sizeof(soname), "lib%s.so.6", libs[i]);
            rc = cc_dlopen(vm, soname);
        }
#endif
        if (rc != 0)
            return -1;
    }
    return 0;
}

static int ffi_index_by_name(VirtualMachine *vm, const char *name) {
    size_t len = strlen(name);
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        if (vm->compiler.ffi_table[i].name &&
            vm->compiler.ffi_table[i].name_len == len &&
            memcmp(vm->compiler.ffi_table[i].name, name, len) == 0)
            return i;
    }
    return -1;
}

static const char *obj_external_name(Obj *obj) {
    return obj && obj_attr(obj)->asm_label ? obj_attr(obj)->asm_label : obj ? obj->name : NULL;
}

static int count_params(Type *ty) {
    int n = 0;
    for (Type *p = ty; p; p = p->next)
        n++;
    return n;
}

// A freestanding program gets libc only by asking for it with -lc, bound by
// name like a header's link("c").
static void take_libc_request(VirtualMachine *vm, const char **libs,
                              int *libs_count, bool freestanding) {
    for (int i = 0; freestanding && i < *libs_count; i++) {
        if (strcmp(libs[i], "c"))
            continue;
        free((char *)libs[i]);
        memmove(&libs[i], &libs[i + 1],
                (size_t)(*libs_count - i - 1) * sizeof *libs);
        (*libs_count)--;
        vm->compiler.libc_requested = true;
        i--;
    }
}

static void register_dynamic_externs(VirtualMachine *vm, Obj *prog) {
    // A prototype whose definition is elsewhere in the program is not extern.
    HashMap defined = {};
    cc_external_definitions(&defined, prog);
    for (Obj *obj = prog; obj; obj = obj->next) {
        const char *extern_name = obj_external_name(obj);
        if (!obj->is_function) {
            if (extern_name && !obj->is_static && !obj->is_tls &&
                !obj->is_definition && !obj->is_tentative && !obj->init_data) {
#ifdef __APPLE__
                // dlsym takes the C name without the Mach-O underscore.
                if (obj_attr(obj)->asm_label && extern_name[0] == '_')
                    extern_name++;
#endif
                cc_register_cdata_placeholder(vm, extern_name);
            }
            continue;
        }
        if ((obj->is_definition && !obj->is_gnu_inline) || !extern_name ||
            cc_is_vm_intrinsic(extern_name) ||
            hashmap_get(&defined, obj->name))
            continue;
        int existing = ffi_index_by_name(vm, extern_name);
        if (existing >= 0) {
            vm->compiler.ffi_table[existing].extern_requested = 1;
            continue;
        }

        int nargs          = count_params(obj->ty->params);
        Type *ret          = obj->ty->return_ty;
        int returns_double = ret->kind == TY_FLOAT ? 2 : is_flonum(ret);
        if (obj->ty->is_variadic)
            cc_register_variadic_cfunc(vm, extern_name, (void *)1, nargs,
                                       returns_double);
        else
            cc_register_cfunc(vm, extern_name, (void *)1, nargs,
                              returns_double);
        vm->compiler.ffi_table[ffi_index_by_name(vm, extern_name)]
            .is_dynamic_placeholder = 1;
    }
    hashmap_deinit_borrowed(&defined);
}

static const char **repl_libs;
static int          repl_libs_count;
static const char **repl_lib_paths;
static int          repl_lib_paths_count;

// Each REPL entry may declare externs; a library opened again fills them in.
static Obj *repl_link_externs(VirtualMachine *vm) {
    register_dynamic_externs(vm, vm->compiler.globals);
    if (load_requested_libraries(vm, repl_libs, repl_libs_count,
                                 repl_lib_paths, repl_lib_paths_count))
        return NULL;
    for (Obj *obj = vm->compiler.globals; obj; obj = obj->next) {
        const char *name = obj_external_name(obj);
        if (!name || obj->is_definition || obj->is_static)
            continue;
        if (obj->is_function) {
            int i = ffi_index_by_name(vm, name);
            if (i >= 0 && vm->compiler.ffi_table[i].is_dynamic_placeholder &&
                (!vm->compiler.ffi_table[i].func_ptr ||
                 vm->compiler.ffi_table[i].func_ptr == (void *)1))
                return obj;
        }
    }
    return NULL;
}

static int verify_dynamic_externs(VirtualMachine *vm) {
    int ok = 1;
    for (int i = 0; i < vm->compiler.ffi_count; i++) {
        ForeignFunc *ff = &vm->compiler.ffi_table[i];
        if (ff->is_dynamic_placeholder &&
            (!ff->func_ptr || ff->func_ptr == (void *)1)) {
            fprintf(stderr, "error: unresolved dynamic library symbol '%s'\n",
                    ff->name);
            ok = 0;
        }
    }
    for (int i = 0; i < vm->compiler.cdata_count; i++) {
        HostData *hd = &vm->compiler.cdata_table[i];
        if (hd->placeholder && hd->referenced && !hd->addr) {
            fprintf(stderr, "error: unresolved dynamic library symbol '%s'\n",
                    hd->name);
            ok = 0;
        }
    }
    return ok ? 0 : -1;
}

static char *read_stdin_to_tmp(void) {
#if defined(_WIN32)
    char  tmpPath[MAX_PATH + 1];
    char  tmpFile[MAX_PATH + 1];
    DWORD len = GetTempPathA(MAX_PATH, tmpPath);
    if (len == 0 || len > MAX_PATH)
        return NULL;
    if (GetTempFileNameA(tmpPath, "asi", 0, tmpFile) == 0)
        return NULL;
    HANDLE h =
        CreateFileA(tmpFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    char   buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
        DWORD written = 0;
        if (!WriteFile(h, buf, (DWORD)n, &written, NULL) ||
            written != (DWORD)n) {
            CloseHandle(h);
            DeleteFileA(tmpFile);
            return NULL;
        }
    }
    if (ferror(stdin)) {
        CloseHandle(h);
        DeleteFileA(tmpFile);
        return NULL;
    }
    CloseHandle(h);
    return _strdup(tmpFile);
#else
    char template[] = "/tmp/cccc-stdin-XXXXXX";
    int  fd         = mkstemp(template);
    if (fd < 0)
        return NULL;
    char    buf[4096];
    ssize_t n;
    while ((n = read(STDIN_FILENO, buf, sizeof(buf))) > 0) {
        ssize_t w = 0;
        while (w < n) {
            ssize_t m = write(fd, buf + w, n - w);
            if (m < 0) {
                close(fd);
                unlink(template);
                return NULL;
            }
            w += m;
        }
    }
    if (n < 0) {
        close(fd);
        unlink(template);
        return NULL;
    }
    if (close(fd) < 0) {
        unlink(template);
        return NULL;
    }
    return strdup(template);
#endif
}

static size_t parse_size(const char *str, const char *flag_name) {
    char  *endptr;
    double value = strtod(str, &endptr);

    if (value < 0) {
        fprintf(stderr, "error: %s must be non-negative\n", flag_name);
        exit(1);
    }

    size_t multiplier = 1;
    if (*endptr != '\0') {
        // Parse suffix (KB, MB, GB, etc.)
        if (strcasecmp(endptr, "kb") == 0 || strcasecmp(endptr, "k") == 0) {
            multiplier = 1024;
        } else if (strcasecmp(endptr, "mb") == 0 ||
                   strcasecmp(endptr, "m") == 0) {
            multiplier = 1024 * 1024;
        } else if (strcasecmp(endptr, "gb") == 0 ||
                   strcasecmp(endptr, "g") == 0) {
            multiplier = 1024 * 1024 * 1024;
        } else if (strcasecmp(endptr, "b") == 0) {
            multiplier = 1; // Bytes
        } else {
            fprintf(stderr,
                    "error: invalid size suffix '%s' for %s (use KB, MB, GB, "
                    "or B)\n",
                    endptr, flag_name);
            exit(1);
        }
    }

    return (size_t)(value * multiplier);
}

static void parse_warning_option(const char *arg, uint64_t *warnings,
                                 uint64_t *warning_errors,
                                 uint64_t *warning_no_errors,
                                 uint64_t *warning_sticky_errors,
                                 int      *warnings_as_errors) {
    if (strcmp(arg, "error") == 0) {
        *warnings_as_errors = 1;
        *warning_no_errors  = 0;
        return;
    }

    if (strncmp(arg, "error=", 6) == 0) {
        const char *name = arg + 6;
        uint64_t    mask = cccc_warning_mask_for_name(name);
        if (!cccc_warning_is_known(name) || cccc_warning_is_group_name(name)) {
            fprintf(stderr, "error: unknown warning option '-Werror=%s'\n",
                    name);
            exit(1);
        }
        *warnings              |= mask;
        *warning_errors        |= mask;
        *warning_no_errors     &= ~mask;
        *warning_sticky_errors |= mask;
        return;
    }

    if (strncmp(arg, "no-error=", 9) == 0) {
        const char *name = arg + 9;
        uint64_t    mask = cccc_warning_mask_for_name(name);
        if (!cccc_warning_is_known(name) || cccc_warning_is_group_name(name)) {
            fprintf(stderr, "error: unknown warning option '-Wno-error=%s'\n",
                    name);
            exit(1);
        }
        // -Werror=<name> is sticky: a later -Wno-error=<name> cannot demote it.
        // Use -Wno-<name> to fully disable (clearing the sticky bit too).
        if (!(*warning_sticky_errors & mask)) {
            *warning_errors    &= ~mask;
            *warning_no_errors |= mask;
        }
        return;
    }

    bool        disable = false;
    const char *name    = arg;
    if (strncmp(arg, "no-", 3) == 0) {
        disable = true;
        name    = arg + 3;
    }

    uint64_t mask = cccc_warning_mask_for_name(name);
    if (!cccc_warning_is_known(name)) {
        fprintf(stderr, "error: unknown warning option '-W%s'\n", arg);
        exit(1);
    }

    if (disable) {
        *warnings              &= ~mask;
        *warning_errors        &= ~mask;
        *warning_no_errors     &= ~mask;
        *warning_sticky_errors &= ~mask;
    } else {
        *warnings |= mask;
    }
}

// NB: the index-of-first-operand parameter is deliberately NOT named `optind`.
// The bundled <getopt.h> defines `optind` as an object-like accessor macro
// (`#define optind (*__cccc_optind_ptr())`, aliasing the host's real getopt
// state), and cccc's preprocessor expands it even in declarator
// position. When cccc compiles its own source (-I include, __CCCC__ defined)
// a parameter named `optind` would become a bogus function-pointer parameter;
// calling through it jumps to an integer. Any other declarator name is fine.
static char **build_source_argv(int *prog_argc, int argc, const char *argv[],
                                int first_operand, int dashdash) {
    int prog_start;
    if (dashdash >= 0) {
        prog_start = dashdash + 1;
        *prog_argc = argc - dashdash; // argv[0] + everything after "--"
    } else {
        prog_start = first_operand;
        *prog_argc = argc - first_operand + 1;
    }

    char **prog_argv = malloc(sizeof(char *) * (size_t)*prog_argc);
    if (!prog_argv)
        error("out of memory");
    prog_argv[0] = (char *)argv[0];
    for (int i = 1; i < *prog_argc; i++)
        prog_argv[i] = (char *)argv[prog_start + i - 1];
    return prog_argv;
}

// VM-only runtime flags a config file can supply. Excludes CCCC_VM_HEAP and
// CCCC_FFI_ERRORS_FATAL, which have their own checks.
static const struct {
    uint32_t    bit;
    const char *name;
} ignored_vm_flag_names[] = {
    {CCCC_ENABLE_DEBUGGER, "--debug"},
    {CCCC_THREAD_SAFETY, "-fthread-safety"},
    {CCCC_NO_DEBUG_ON_CRASH, "--no-debug-on-crash"},
    {CCCC_TRAP_FP_DIVZERO, "-ftrap-fp-divzero"},
};

// A VM-only option typed on the command line (not from a config file).
#define NOTE_VM_ONLY(name)                          \
    do {                                            \
        if (optind > first_cli_arg && !vm_only_opt) \
            vm_only_opt = (name);                   \
    } while (0)

// Drops the VM-only bits a config file supplied; a compile cannot enforce them.
static uint32_t strip_vm_flags(uint32_t flags) {
    uint32_t relevant = CCCC_SAFETY_DETECTORS;
    for (size_t i = 0;
         i < sizeof(ignored_vm_flag_names) / sizeof(ignored_vm_flag_names[0]);
         i++)
        relevant |= ignored_vm_flag_names[i].bit;
    return flags & ~relevant;
}

static int watch_dep_file(char *key, int keylen, void *val, void *data) {
    (void)val;
    (void)data;
    char *path = strndup(key, (size_t)keylen);
    cc_watch_add(path);
    free(path);
    return 0;
}

static int watch_root_deps(char *key, int keylen, void *val, void *data) {
    (void)key;
    (void)keylen;
    hashmap_foreach((HashMap *)val, watch_dep_file, data);
    return 0;
}

// Starts the watcher and seeds it with the program's own files (those the
// preprocessor read from disk, never the embedded headers), then the
// --watch-path/--watch-ignore entries.
static void watch_begin(VirtualMachine *vm, const CcWatchOptions *wo,
                        const char **paths, int paths_count,
                        const char **ignores, int ignores_count) {
    if (!cc_watch_init(wo)) {
        fprintf(stderr, "error: --watch: cannot start the file watcher\n");
        exit(1);
    }
    for (File **f = vm->compiler.input_files; f && *f; f++) {
        const char *n = (*f)->name;
        if (n && !(*f)->is_system_header && access(n, R_OK) == 0)
            cc_watch_add(n);
    }
    // Headers only the comptime pass reads are not among them.
    hashmap_foreach(&vm->compiler.deps.tu_deps, watch_root_deps, NULL);
    for (int i = 0; i < paths_count; i++)
        cc_watch_add(paths[i]);
    for (int i = 0; i < ignores_count; i++)
        cc_watch_ignore(ignores[i]);
    if (!cc_watch_arm())
        fprintf(stderr, "warning: --watch: some directories cannot be "
                        "watched\n");
}

typedef struct {
    const char *mode;
    const char *input;
    bool        text;
    bool        json;
    bool        ran;
} VmProfileReport;

// Modes that never run the program report the comptime profile only, and
// write its JSON (in place of the text report) to stderr so it can't mix
// with C written to stdout.
static int report_vm_profile(VirtualMachine *vm, const VmProfileReport *r,
                             int exit_code) {
    if (r->text && (r->ran || !r->json))
        cc_vm_profile_print(vm, stderr, r->ran);
    if (r->json && cc_vm_profile_write_json(vm, r->ran ? stdout : stderr,
                                            r->mode, r->input, r->ran) != 0) {
        fprintf(stderr, "error: failed to write VM profile JSON\n");
        if (exit_code == 0 || exit_code == 42)
            exit_code = 1;
    }
    return exit_code;
}

// How a run under --watch ends.
static void watch_after_run(int status) {
    fflush(NULL);
    fprintf(stderr, "watch: exited with %d; waiting for changes\n", status);
    cc_watch_wait();
    cc_watch_reexec();
}

static void report_vm_profile_on_exit(VirtualMachine *vm, void *ctx) {
    fflush(stdout);
    report_vm_profile(vm, ctx, 0);
}

// A library that ships in the binary: the header that --plugin=<name> includes.
static const char *bundled_plugin(const char *name) {
    return !strcmp(name, "checked")  ? "cccc/checked.h"
           : !strcmp(name, "borrow") ? "cccc/borrow.h"
           : !strcmp(name, "safec")  ? "cccc/safec.h"
           : !strcmp(name, "methods") ? "cccc/methods.h"
           : !strcmp(name, "arguments") ? "cccc/arguments.h"
           : !strcmp(name, "operators") ? "cccc/operators.h"
           : !strcmp(name, "constructors") ? "cccc/constructors.h"
           : !strcmp(name, "new")          ? "cccc/new.h"
           : !strcmp(name, "derive")       ? "cccc/derive.h"
                                        : NULL;
}

// A path as given, else <name>.c in the -I directories.
static char *resolve_plugin(const char *name, const char **dirs, int ndirs) {
    struct stat st; // a directory named like a bundled plugin is not it
    if (stat(name, &st) == 0 && S_ISREG(st.st_mode) && access(name, R_OK) == 0)
        return strdup(name);
    char path[4096];
    for (int i = 0; i < ndirs; i++) {
        snprintf(path, sizeof path, "%s/%s.c", dirs[i], name);
        if (access(path, R_OK) == 0)
            return strdup(path);
    }
    return NULL;
}

// The warnings the --testing guard's child printed; this compile skips them.
static void load_shown_warnings(VirtualMachine *vm, FILE *record) {
    HashMap *shown = &vm->compiler.shown_warnings;
    char    *text  = NULL;
    size_t   cap   = 0;
    rewind(record);
    while (getdelim(&text, &cap, '\0', record) > 0) {
        intptr_t times = (intptr_t)hashmap_get(shown, text);
        hashmap_put(shown, text, (void *)(times + 1));
    }
    free(text);
    fclose(record);
}

int main(int argc, const char *argv[]) {
    /* Initialise and install libbacktrace crash handler as early as possible
     * so that any fault during parse/codegen/VM produces a symbolic host
     * C stack trace to stderr before the process dies. */
    cc_host_backtrace_init(argv[0]);
    cc_host_backtrace_install_fatal();

    int          exit_code           = 0;
    const char **input_files         = NULL;
    int          input_files_count   = 0;
    CcUnit *volatile unit            = NULL;
    const char **inc_paths           = NULL; // -I
    int          inc_paths_count     = 0;
    const char **lib_paths           = NULL; // -L / --library-path
    int          lib_paths_count     = 0;
    const char **libs                = NULL; // --library
    int          libs_count          = 0;
    const char **cc_args             = NULL; // words after "--" for the host cc
    int          cc_args_count       = 0;
    const char **plugins             = NULL; // --plugin
    const char **unit_inputs         = NULL; // inputs, then resolved plugins
    int          plugins_count       = 0;
    const char **defines             = NULL; // -D
    int          defines_count       = 0;
    const char **undefs              = NULL; // -U
    int          undefs_count        = 0;
    char        *out_file            = NULL; // -o (single)
    bool         out_file_is_tmp     = false; // --testing --native, no -o
    int          dump_ast            = 0;    // --emit=ast
    int          disassemble         = 0;    // -d
    int          verbose             = 0;    // -v
    uint32_t flags = CCCC_VM_HEAP; // CCCCFlags bitfield for runtime features;
                                   // VM heap is on by default
    bool vm_heap_disable_requested =
        false; // True if -fno-vm-heap was passed (now toggles the heap off)

    uint32_t cli_flags_mask = 0; // Safety bits named on the command line; they
                                 // win over #pragma cccc config
    int   print_tokens        = 0;    // --emit=tokens
    int   preprocess_only     = 0;    // --emit=preprocessed
    int   dump_expanded_only  = 0;    // --emit=expanded, lowered, cbmc
    int   emit_generated_only = 0;    // --emit=lowered
    int   emit_cbmc           = 0;    // --emit=cbmc
    bool  emit_given          = false; // --emit
    int   skip_preprocess     = 0;    // -X
    bool  freestanding        = false; // -ffreestanding
    int   output_json         = 0;    // -j (general "emit JSON" flag)
    int   output_ffi_decls    = 0;    // --emit=decls
    char *deps_file           = NULL; // --deps-file=PATH
    bool allow_url = false; // --allow-url
    bool        sandbox             = false; // --sandbox
    const char **sandbox_reads       = NULL;  // --sandbox-read
    int          sandbox_reads_count = 0;
    const char **sandbox_execs       = NULL;  // --sandbox-exec
    int          sandbox_execs_count = 0;
#ifdef CCCC_HAS_CURL
    char  *url_cache_dir   = NULL;    // --url-cache-dir
    int    url_cache_clear = 0;       // --url-cache-clear
    int    url_timeout     = 0;       // --url-timeout (0 = use default)
    size_t url_max_size    = 0;       // --url-max-size (0 = use default)
#endif
    int      run_mode              = 0; // cccc run
    int      test_run_mode         = 0; // --test-run[=LEVEL]
    uint32_t test_run_flags        = 0; // safety bits for the --test-run smoke run
    bool asm_only = false;
    bool no_warnings = false;
    int native_object = 0; // -c: native compile, stop before linking
    int compile_only = 0; // -c (set whenever -c/--compile is given; semantics:
                          //   "compile, do not execute". a native build hands off to
                          //   the system compiler.)
    int      max_errors         = 20; // --max-errors (default: 20)
    bool     max_errors_on_cli  = false;
    int      warnings_as_errors = 0;  // -Werror / --Werror
    uint64_t warnings           = CCCC_WARN_ON_BY_DEFAULT;
    uint64_t warning_errors     = CCCC_WARN_ERROR_BY_DEFAULT;
    uint64_t warning_no_errors  = 0;
    uint64_t warning_sticky_errors =
        0; // bits pinned by -Werror=<name>; resist -Wno-error=<name>
    size_t embed_limit           = 0;  // --embed-limit (0 = use default)
    int    embed_hard_error      = 0;  // --embed-hard-limit
    int    macro_recursion_limit = -1; // --macro-recursion-limit
    int    repl_mode             = 0;  // cccc repl
    char **preludes              = NULL; // --prelude[-std], as #include
    int    preludes_count        = 0;
    int asm_passthru                      = 0;    // -fasm-passthru
    const char  *std_arg                  = NULL; // --std=<standard>
    const char **ffi_allow_args           = NULL;
    int          ffi_allow_args_count     = 0;
    const char **ffi_deny_args            = NULL;
    int          ffi_deny_args_count      = 0;
    int          disable_all_ffi          = 0;
    unsigned     comptime_allow_mask         = 0;
    int          ffi_errors_fatal         = 0;
    int          enable_ffi_type_checking = 0;
    int          vm_profile               = 0;
    const char  *vm_only_opt              = NULL; // first VM-only option typed on the command line
    int          vm_profile_text          = 0;
    int          vm_profile_ran           = 0;
    VmProfileReport profile_ctx                 = {0};
    const char  *entry_name               = NULL; // -e / --entry
    enum {
        COMPILE_NONE,
        COMPILE_NATIVE,
        COMPILE_GENERATED
    } compile_format            = COMPILE_NONE;
    int no_comptime             = 0; // -fno-comptime
    bool ms_extensions          = false;
    int         testing_mode  = 0; // the suite runs now (--testing alone, or the guard's child)
    bool        testing_flag  = false; // --testing
    FILE       *warning_record = NULL; // what the --testing guard printed
    const char *test_only_opt = NULL; // last test-only option on the command line
    // --testing[=vm|native]: bare -t/--testing defaults to VM (today's
    // behaviour, unchanged); =native drives a serialized-harness a native build
    // round-trip.
    enum {
        TESTING_BACKEND_VM,
        TESTING_BACKEND_NATIVE
    } testing_backend          = TESTING_BACKEND_VM;
    const char  *test_glob     = NULL;            // --test=GLOB
    const char  *suite_filter  = NULL;            // --test-suite=NAME
    int          list_tests    = 0;               // --list-tests
    int          fail_fast     = 0;               // --fail-fast
    int          test_timeout  = 0;               // --test-timeout=N
    CcTestFormat test_format   = TEST_FORMAT_TAP; // --test-format=FORMAT
    int          build_mode    = 0;               // cccc build
    CcBuildOptions build_opts = {.jobs = 1}; // filled from build_words
    const char   **build_words      = NULL; // words after the build file
    int            build_words_count = 0;
    bool         watch                  = false; // --watch
    bool         watch_clear            = false; // --watch-clear
    bool         watch_restart          = false; // --watch-restart
    int          watch_debounce         = 100;   // --watch-debounce=MS
    const char **watch_paths            = NULL;  // --watch-path=PATH
    int          watch_paths_count      = 0;
    const char **watch_ignores          = NULL;  // --watch-ignore=GLOB
    int          watch_ignores_count    = 0;

    if (argc <= 1) {
        cccc_print_help(argv[0], 0);
        exit(1);
    }

    const struct option *long_options = cccc_long_options;
    const char         **orig_argv = argv; // watch restarts re-read the config
    Subcommand           sub       = subcommand_named(argv[1]);
    bool                 compile_word = !strcmp(argv[1], "compile");
    // Drops the subcommand word, since the config splice inserts at argv[1].
    static const char **peeled_words[2]; // argv points into them until exit
    int                 num_peeled = 0;
    #define PEEL_SUBCOMMAND()                                                  \
        do {                                                                   \
            const char **peeled = malloc(sizeof *peeled * (size_t)argc);       \
            peeled_words[num_peeled++] = peeled;                               \
            if (!peeled)                                                       \
                error("out of memory");                                        \
            peeled[0] = argv[0];                                               \
            for (int i = 2; i <= argc; i++)                                    \
                peeled[i - 1] = argv[i]; /* argv[argc] is the terminator */    \
            argv = peeled;                                                     \
            argc--;                                                            \
        } while (0)
    if (sub != SUB_COMPILE || compile_word)
        PEEL_SUBCOMMAND();
    usage_sub = sub;
    argv = cccc_config_expand(&argc, argv, sub == SUB_BUILD);
    // A project command expands to its own subcommand word.
    if (sub == SUB_COMPILE && !compile_word && argc > 1 &&
        (subcommand_named(argv[1]) != SUB_COMPILE ||
         !strcmp(argv[1], "compile"))) {
        compile_word = !strcmp(argv[1], "compile");
        sub          = subcommand_named(argv[1]);
        PEEL_SUBCOMMAND();
        usage_sub = sub;
    }
    #undef PEEL_SUBCOMMAND
    // The config's default command stands in for a missing word; a bare
    // --testing keeps meaning "run the tests".
    if (sub == SUB_COMPILE && !compile_word) {
        const char *def = cccc_config_default_command();
        if (def && !testing_requested(argc, argv)) {
            sub       = subcommand_named(def);
            usage_sub = sub;
        }
    }
    // The config files' options come first, then the command line's.
    int first_cli_arg = 1 + cccc_config_option_count();

    for (int i = 1; i < argc && strcmp(argv[i], "--"); i++) {
        // getopt_long would take --include for --include-path.
        if (!strcmp(argv[i], "--include") ||
            !strncmp(argv[i], "--include=", 10)) {
            fprintf(stderr, "error: unknown option --include; use "
                            "--include-path, or -include for a prelude "
                            "header\n");
            usage(argv[0], 1);
        }
        if (!strncmp(argv[i], "-c=", 3) || !strncmp(argv[i], "--compile=", 10)) {
            fprintf(stderr, "error: -c takes no format: -c writes an object "
                            "file and --lowered writes lowered C; a bare "
                            "compile builds an executable\n");
            usage(argv[0], 1);
        }
        if (!strncmp(argv[i], "-std=", 5)) {
            size_t len   = strlen(argv[i]) + 2;
            char  *alias = malloc(len);
            snprintf(alias, len, "-%s", argv[i]);
            argv[i] = alias;
        }
        // getopt_long would read -include as a bundle of short options.
        if (!strcmp(argv[i], "-include"))
            argv[i] = "--prelude";
        else if (!strncmp(argv[i], "-include=", 9)) {
            size_t len = strlen(argv[i] + 9) + sizeof("--prelude=");
            char  *alias = malloc(len);
            snprintf(alias, len, "--prelude=%s", argv[i] + 9);
            argv[i] = alias; // kept for the life of the process
        }
    }

    // Find "--" separator: args after it are forwarded to the compiled program
    int dashdash = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            dashdash = i;
            break;
        }
    }
    int         getopt_argc = (dashdash >= 0) ? dashdash : argc;
    if (dashdash >= 0 && sub == SUB_COMPILE) {
        cc_args       = argv + dashdash + 1;
        cc_args_count = argc - dashdash - 1;
    }
    if (sub == SUB_BUILD) {
        // Everything after the build file belongs to the build.
        for (int i = 1; i < getopt_argc; i++) {
            if (argv[i][0] == '-' && argv[i][1]) {
                if (cccc_option_takes_value(argv[i]))
                    i++;
                continue;
            }
            build_words_count = getopt_argc - i - 1;
            build_words = malloc(sizeof *build_words * (build_words_count + 1));
            memcpy(build_words, argv + i + 1,
                   sizeof *build_words * build_words_count);
            getopt_argc = i + 1;
            break;
        }
    }
    const char *optstring   = cccc_optstring;
    int         opt;
    opterr = 0; // we'll handle errors explicitly
    while ((opt = getopt_long(getopt_argc, (char *const *)argv, optstring,
                              long_options, NULL)) != -1) {
        if (opt == 'f') { // -fNAME dispatches as the option it names
            opt = cccc_f_flag_code(optarg);
            if (!opt) {
                fprintf(stderr, "error: unknown option -f%s\n", optarg);
                usage(argv[0], 1);
            }
        }
        switch (opt) {
            case 'h':
                usage(argv[0], 0);
                break;
            case 1118: // --version
                print_version();
                exit(0);
            case 1172: // --list-warnings
                cccc_print_warning_names(stdout);
                exit(0);
            case 'o':
                if (out_file) {
                    fprintf(stderr, "error: only one -o/--out allowed\n");
                    usage(argv[0], 1);
                }
                out_file = strdup(optarg);
                break;
            case 'e':
                entry_name = optarg;
                break;
            case 'd':
                NOTE_VM_ONLY("-d");
                disassemble = 1;
                break;
            case 'v':
                verbose = 1;
                break;
            case 1162: // --debug
                flags |= CCCC_ENABLE_DEBUGGER;
                break;
            case 'I':
                inc_paths = realloc(inc_paths,
                                    sizeof(*inc_paths) * (inc_paths_count + 1));
                inc_paths[inc_paths_count++] = strdup(optarg);
                break;
            case 'L':
                lib_paths = realloc(lib_paths,
                                    sizeof(*lib_paths) * (lib_paths_count + 1));
                lib_paths[lib_paths_count++] = strdup(optarg);
                break;
            case 'l': // --library
                libs = realloc(libs, sizeof(*libs) * (libs_count + 1));
                libs[libs_count++] = strdup(optarg);
                break;
            case 'D':
                defines =
                    realloc(defines, sizeof(*defines) * (defines_count + 1));
                defines[defines_count++] = strdup(optarg);
                break;
            case 1152:   // --prelude
            case 1153: // --prelude-std
                preludes = realloc(preludes, sizeof(*preludes) *
                                                 (preludes_count + 1));
                preludes[preludes_count++] =
                    forced_include_line(optarg, opt == 1153);
                break;
            case 'U':
                undefs = realloc(undefs, sizeof(*undefs) * (undefs_count + 1));
                undefs[undefs_count++] = strdup(optarg);
                break;
            case 'T': // -fthread-safety
                NOTE_VM_ONLY("-fthread-safety");
                cccc_vm_flag_option(opt, NULL, &flags, &cli_flags_mask, NULL, 0);
                break;
            case '0':
            case '1':
            case '2':
            case '3':
                NOTE_VM_ONLY("-0..-3");
                cccc_vm_flag_option(opt, NULL, &flags, &cli_flags_mask, NULL, 0);
                break;
            case 1012: { // --safety=LIST
                NOTE_VM_ONLY("--safety");
                char bad[64];
                if (!cccc_vm_flag_option(opt, optarg, &flags, &cli_flags_mask,
                                         bad, sizeof bad)) {
                    fprintf(stderr, "error: unknown --safety detector '%s'\n",
                            bad);
                    usage(argv[0], 1);
                }
                break;
            }
            case 'V':
                NOTE_VM_ONLY("-fno-vm-heap");
                // VM heap is on by default; -fno-vm-heap toggles it off.
                vm_heap_disable_requested = true;
                break;
            case 1165: // -fno-comptime
                no_comptime = 1;
                break;
            case 'X': // -fno-preprocess
                skip_preprocess = 1;
                break;
            case 1171: // -fms-extensions
                ms_extensions = true;
                break;
            case 1163: // -ffreestanding
                freestanding = true;
                break;
            case 'j':
                output_json = 1;
                break;
            case 'c': // -c: an object file, no link
                if (compile_format == COMPILE_GENERATED) {
                    fprintf(stderr,
                            "error: -c, -S and --emit=lowered cannot be combined\n");
                    usage(argv[0], 1);
                }
                compile_format = COMPILE_NATIVE;
                compile_only   = 1;
                native_object  = 1;
                break;
            case 'S': // -S: host assembly, no assemble or link
                if (compile_format == COMPILE_GENERATED) {
                    fprintf(stderr,
                            "error: -c, -S and --emit=lowered cannot be combined\n");
                    usage(argv[0], 1);
                }
                compile_format = COMPILE_NATIVE;
                compile_only   = 1;
                native_object  = 1;
                asm_only       = true;
                break;
            case 1170: // --emit=KIND
                if (emit_given) {
                    fprintf(stderr, "error: only one --emit allowed\n");
                    usage(argv[0], 1);
                }
                emit_given = true;
                if (!strcmp(optarg, "preprocessed"))
                    preprocess_only = 1;
                else if (!strcmp(optarg, "expanded"))
                    dump_expanded_only = 1;
                else if (!strcmp(optarg, "cbmc"))
                    dump_expanded_only = emit_cbmc = 1;
                else if (!strcmp(optarg, "tokens"))
                    print_tokens = 1;
                else if (!strcmp(optarg, "ast"))
                    dump_ast = 1;
                else if (!strcmp(optarg, "decls"))
                    output_ffi_decls = 1;
                else if (!strcmp(optarg, "lowered")) {
                    if (compile_format != COMPILE_NONE) {
                        fprintf(stderr, "error: -c, -S and --emit=lowered "
                                        "cannot be combined\n");
                        usage(argv[0], 1);
                    }
                    compile_format      = COMPILE_GENERATED;
                    dump_expanded_only  = 1;
                    emit_generated_only = 1;
                } else {
                    fprintf(stderr,
                            "error: unknown --emit kind '%s' (use "
                            "preprocessed, expanded, cbmc, tokens, ast, decls "
                            "or lowered)\n",
                            optarg);
                    usage(argv[0], 1);
                }
                break;
#ifdef CCCC_HAS_CURL
            case 1008:
                url_cache_dir = strdup(optarg);
                break;
            case 1009:
                url_cache_clear = 1;
                break;
            case 1010: { // --url-timeout
                char *end;
                long  secs = strtol(optarg, &end, 10);
                if (*end != '\0' || secs <= 0 || secs > 24L * 60 * 60) {
                    fprintf(stderr, "error: --url-timeout expects a positive "
                                    "number of seconds (max 86400)\n");
                    exit(1);
                }
                url_timeout = (int)secs;
                break;
            }
            case 1011: // --url-max-size
                url_max_size = parse_size(optarg, "--url-max-size");
                break;
#endif
            case 1146: // --allow-url
                allow_url = true;
                break;
            case 1147: // --sandbox
                sandbox = true;
                break;
            case 1149: // --sandbox-read
                sandbox_reads =
                    realloc(sandbox_reads,
                            sizeof(*sandbox_reads) * (sandbox_reads_count + 1));
                sandbox_reads[sandbox_reads_count++] = strdup(optarg);
                break;
            case 1150: // --sandbox-exec
                sandbox_execs =
                    realloc(sandbox_execs,
                            sizeof(*sandbox_execs) * (sandbox_execs_count + 1));
                sandbox_execs[sandbox_execs_count++] = strdup(optarg);
                break;
            case 'n': // --max-errors
                max_errors_on_cli |= optind > first_cli_arg;
                max_errors         = atoi(optarg);
                if (max_errors <= 0) {
                    fprintf(stderr,
                            "error: --max-errors must be a positive integer\n");
                    usage(argv[0], 1);
                }
                break;
            case 'w': // -w: silence warnings
                no_warnings = true;
                break;
            case 1164: // --Werror
                warnings_as_errors = 1;
                warning_no_errors  = 0;
                break;
            case 'W':
                parse_warning_option(optarg, &warnings, &warning_errors,
                                     &warning_no_errors, &warning_sticky_errors,
                                     &warnings_as_errors);
                break;
            case 1048: // --embed-limit
                embed_limit = parse_size(optarg, "--embed-limit");
                break;
            case 1060: // --embed-hard-limit
                embed_hard_error = 1;
                break;
            case 1115: { // --macro-recursion-limit
                char *end = NULL;
                long  val = strtol(optarg, &end, 10);
                if (!optarg[0] || *end != '\0' || val < 0 || val > INT32_MAX) {
                    fprintf(stderr, "error: --macro-recursion-limit must be a "
                                    "non-negative integer\n");
                    usage(argv[0], 1);
                }
                macro_recursion_limit = (int)val;
                break;
            }
            case 1166: // --std=<standard>
                std_arg = optarg;
                break;
            case 1052: // --ffi-allow
                ffi_allow_args =
                    realloc(ffi_allow_args, sizeof(*ffi_allow_args) *
                                                (ffi_allow_args_count + 1));
                ffi_allow_args[ffi_allow_args_count++] = strdup(optarg);
                break;
            case 1053: // --ffi-deny
                ffi_deny_args =
                    realloc(ffi_deny_args,
                            sizeof(*ffi_deny_args) * (ffi_deny_args_count + 1));
                ffi_deny_args[ffi_deny_args_count++] = strdup(optarg);
                break;
            case 1134: // -fno-ffi
                disable_all_ffi = 1;
                break;
            case 1142: // --no-config, --show-config, --trust, --untrust:
            case 1143: // handled in cccc_config_expand
            case 1144:
            case 1145:
            case 1148:
                break;
            case 1141: { // --comptime-allow
                char bad[64];
                if (!cccc_comptime_parse_classes(optarg, &comptime_allow_mask,
                                                 bad, sizeof(bad))) {
                    fprintf(stderr,
                            "error: --comptime-allow: unknown class '%s' "
                            "(valid: fs, process, dlopen, thread, all)\n",
                            bad);
                    exit(1);
                }
                break;
            }
            case 1168: // --plugin
                plugins = realloc(plugins, sizeof(*plugins) * (plugins_count + 1));
                plugins[plugins_count++] = strdup(optarg);
                break;
            case 1169: // --plugin-opt
                if (!strchr(optarg, '=')) {
                    fprintf(stderr, "error: --plugin-opt wants key=value\n");
                    usage(argv[0], 1);
                }
                cccc_plugin_opt_add(optarg);
                break;
            case 1055: // --ffi-errors-fatal
                ffi_errors_fatal  = 1;
                flags            |= CCCC_FFI_ERRORS_FATAL;
                break;
            case 1116: // -ftrap-fp-divzero
                NOTE_VM_ONLY("-ftrap-fp-divzero");
                cccc_vm_flag_option(opt, NULL, &flags, &cli_flags_mask, NULL, 0);
                break;
            case 1024:
                enable_ffi_type_checking = 1;
                break;
            case 1056: // --vm-profile
                NOTE_VM_ONLY("--vm-profile");
                vm_profile      = 1;
                vm_profile_text = 1;
                break;
            case 'A':  // -fasm-passthru
                asm_passthru = 1;
                break;
            case 't': // --testing
                testing_flag = true;
                break;
            case 1160: // --native
                testing_backend = TESTING_BACKEND_NATIVE;
                if (optind > first_cli_arg)
                    test_only_opt = "--native";
                break;
            case 1061: // --test=GLOB
                test_glob     = optarg;
                if (optind > first_cli_arg)
                    test_only_opt = "--test";
                break;
            case 1062: // --test-suite=NAME
                suite_filter  = optarg;
                if (optind > first_cli_arg)
                    test_only_opt = "--test-suite";
                break;
            case 1063: // --list-tests
                list_tests    = 1;
                if (optind > first_cli_arg)
                    test_only_opt = "--list-tests";
                break;
            case 1064: // --fail-fast
                fail_fast     = 1;
                if (optind > first_cli_arg)
                    test_only_opt = "--fail-fast";
                break;
            case 1065: // --test-timeout=N
                test_timeout  = atoi(optarg);
                if (optind > first_cli_arg)
                    test_only_opt = "--test-timeout";
                break;
            case 1124: // --deps-file=PATH
                free(deps_file);
                deps_file = strdup(optarg);
                break;
            case 1071: // --no-debug-on-crash
                flags |= CCCC_NO_DEBUG_ON_CRASH;
                break;
            case 1128:   // --watch
                NOTE_VM_ONLY("--watch");
                watch = true;
                break;
            case 1129:   // --watch-path=PATH
                NOTE_VM_ONLY("--watch-path");
            case 1130: { // --watch-ignore=GLOB
                NOTE_VM_ONLY("--watch-ignore");
                bool         path_opt = opt == 1129;
                const char **list     = path_opt ? watch_paths : watch_ignores;
                int         *count =
                    path_opt ? &watch_paths_count : &watch_ignores_count;
                const char **tmp = realloc(list, (*count + 1) * sizeof(*list));
                if (!tmp) {
                    fprintf(stderr, "error: out of memory\n");
                    return 1;
                }
                tmp[(*count)++] = optarg;
                if (path_opt)
                    watch_paths = tmp;
                else
                    watch_ignores = tmp;
                watch = true;
                break;
            }
            case 1131: { // --watch-debounce=MS
                NOTE_VM_ONLY("--watch-debounce");
                char *end = NULL;
                long  ms  = strtol(optarg, &end, 10);
                if (*optarg == 0 || *end || ms < 0 || ms > 60000) {
                    fprintf(stderr,
                            "error: --watch-debounce needs milliseconds "
                            "(0-60000)\n");
                    usage(argv[0], 1);
                }
                watch_debounce = (int)ms;
                watch          = true;
                break;
            }
            case 1132: // --watch-clear
                NOTE_VM_ONLY("--watch-clear");
                watch_clear = true;
                watch       = true;
                break;
            case 1121: { // --test-run[=LEVEL]
                test_run_mode     = 1;
                const char *level = optarg;
                if (level && level[0] == '=')
                    level++;
                int n = -1;
                if (!level || !*level || strcmp(level, "max") == 0)
                    n = 3;
                else if (strcmp(level, "none") == 0)
                    n = 0;
                else if (strcmp(level, "basic") == 0)
                    n = 1;
                else if (strcmp(level, "standard") == 0)
                    n = 2;
                else if (level[0] >= '0' && level[0] <= '3' && !level[1])
                    n = level[0] - '0';
                if (n < 0) {
                    fprintf(stderr,
                            "error: invalid --test-run level '%s' (use "
                            "none/basic/standard/max or 0/1/2/3)\n",
                            level);
                    usage(argv[0], 1);
                }
                test_run_flags = n ? cc_safety_level_bits(n) : CCCC_VM_HEAP;
                break;
            }
            case 1133: // --watch-restart
                NOTE_VM_ONLY("--watch-restart");
                watch_restart = true;
                watch         = true;
                break;
            case 1066: // --test-format=FORMAT
                if (strcmp(optarg, "tap") == 0) {
                    test_format = TEST_FORMAT_TAP;
                } else if (strcmp(optarg, "plain") == 0) {
                    test_format = TEST_FORMAT_PLAIN;
                } else if (strcmp(optarg, "json") == 0) {
                    test_format = TEST_FORMAT_JSON;
                } else {
                    fprintf(stderr,
                            "error: invalid --test-format '%s' "
                            "(use 'tap', 'plain', or 'json')\n",
                            optarg);
                    usage(argv[0], 1);
                }
                if (optind > first_cli_arg)
                    test_only_opt = "--test-format";
                break;
            case '?': {
                const char *typed = argv[optind - 1];
                // 0 and ':' would match in the optstring; a long option
                // without a letter reports its value in optopt.
                bool is_short = optopt > 0 && optopt <= 255 && optopt != ':' &&
                                strchr(cccc_optstring, optopt);
                bool        is_long = !strncmp(typed, "--", 2);
                const char *equals  = is_long ? strchr(typed, '=') : NULL;
                if (optopt && equals)
                    fprintf(stderr, "error: option %.*s takes no argument\n",
                            (int)(equals - typed), typed);
                else if (optopt > 255 || (is_short && is_long))
                    fprintf(stderr, "error: option %s requires an argument\n",
                            typed);
                else if (is_short)
                    fprintf(stderr, "error: option -%c requires an argument\n",
                            optopt);
                else if (optopt)
                    fprintf(stderr, "error: unknown option -%c\n", optopt);
                else
                    fprintf(stderr, "error: unknown option %s\n", typed);
                usage(argv[0], 1);
                break;
            }
            default:
                usage(argv[0], 1);
        }
    }

    // Level 1 and up, and every detector that keeps its metadata in the VM
    // heap, need it.
    if (vm_heap_disable_requested) {
        if (flags & CCCC_VM_HEAP_TRIGGERS & ~(uint32_t)CCCC_VM_HEAP) {
            fprintf(stderr, "error: -fno-vm-heap cannot be combined with "
                            "-1..-3 or a safety detector that needs the VM "
                            "heap (bounds, uaf, types, heap-canaries, leaks, "
                            "tagging)\n");
            usage(argv[0], 1);
        }
        flags          &= ~CCCC_VM_HEAP;
        cli_flags_mask |= CCCC_VM_HEAP;
    }

    /* Remaining arguments are input files (positional, up to "--" if present)
     */
    for (int i = optind; i < getopt_argc; i++) {
        const char *a = argv[i];
        if (strncmp(a, "-", sizeof("-")) == 0) {
            input_files = realloc(input_files, sizeof(*input_files) *
                                                   (input_files_count + 1));
            input_files[input_files_count++] = strdup("-");
        } else {
            input_files = realloc(input_files, sizeof(*input_files) *
                                                   (input_files_count + 1));
            input_files[input_files_count++] = strdup(a);
        }
    }
    // --testing alone runs the suite. With another mode it is a guard: the suite
    // runs first in a child, and the mode goes on only if every test passes.
    if (testing_flag) {
        bool outputs = compile_format != COMPILE_NONE || preprocess_only ||
                       dump_expanded_only || print_tokens || output_ffi_decls ||
                       dump_ast || test_run_mode || disassemble ||
                       (out_file && testing_backend != TESTING_BACKEND_NATIVE);
        if (sub == SUB_REPL) {
            fprintf(stderr, "error: --testing cannot be combined with repl\n");
            usage(argv[0], 1);
        }
        if (sub == SUB_COMPILE && !compile_word && !outputs) {
            testing_mode = 1;
        } else if (list_tests) {
            fprintf(stderr, "error: --list-tests cannot be combined with "
                            "another mode\n");
            usage(argv[0], 1);
        } else {
            // Unbuffered: the suite's own forks must not write it again.
            warning_record = tmpfile();
            if (warning_record) {
                setvbuf(warning_record, NULL, _IONBF, 0);
                fcntl(fileno(warning_record), F_SETFD, FD_CLOEXEC);
            }
            fflush(stdout);
            fflush(stderr);
            pid_t pid = fork();
            if (pid < 0) {
                fprintf(stderr, "error: --testing: fork failed: %s\n",
                        strerror(errno));
                exit(1);
            }
            if (pid == 0) {
                testing_mode        = 1;
                watch               = false; // the parent watches
                sub                 = SUB_COMPILE;
                compile_format      = COMPILE_NONE;
                compile_only        = 0;
                native_object       = 0;
                asm_only            = false;
                preprocess_only     = dump_expanded_only = print_tokens = 0;
                output_ffi_decls    = dump_ast = emit_generated_only = 0;
                test_run_mode       = 0;
                disassemble         = 0;
                flags              &= ~(uint32_t)CCCC_ENABLE_DEBUGGER;
                deps_file           = NULL;
                if (testing_backend != TESTING_BACKEND_NATIVE) {
                    out_file      = NULL;
                    cc_args_count = 0;
                }
            } else {
                int st;
                while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
                    ;
                if (!WIFEXITED(st) || WEXITSTATUS(st)) {
                    int code = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
                    if (!watch)
                        exit(code);
                    // Wait for a save, then run the gate again.
                    CcWatchOptions wo = {
                        .debounce_ms = watch_debounce,
                        .clear       = watch_clear,
                        .argv        = (char **)orig_argv,
                    };
                    if (!cc_watch_init(&wo)) {
                        fprintf(stderr, "error: --watch: cannot start the "
                                        "file watcher\n");
                        exit(1);
                    }
                    for (int i = 0; i < input_files_count; i++)
                        cc_watch_add(input_files[i]);
                    for (int i = 0; i < watch_paths_count; i++)
                        cc_watch_add(watch_paths[i]);
                    for (int i = 0; i < watch_ignores_count; i++)
                        cc_watch_ignore(watch_ignores[i]);
                    cc_watch_arm();
                    fflush(NULL);
                    fprintf(stderr, "watch: tests failed with %d; waiting for "
                                    "changes\n", code);
                    cc_watch_wait();
                    cc_watch_reexec();
                }
                testing_backend = TESTING_BACKEND_VM;
                test_only_opt   = NULL;
            }
        }
    }
    switch (sub) {
        case SUB_RUN:
            run_mode = 1;
            break;
        case SUB_DEBUG:
            flags |= CCCC_ENABLE_DEBUGGER;
            break;
        case SUB_BUILD:
            build_mode = 1;
            break;
        case SUB_REPL:
            repl_mode = 1;
            break;
        case SUB_COMPILE:
            if (!testing_mode && compile_format == COMPILE_NONE && !build_mode &&
                !preprocess_only && !dump_expanded_only && !print_tokens &&
                !output_ffi_decls && !dump_ast && !disassemble) {
                compile_format = COMPILE_NATIVE;
                compile_only   = 1;
            }
            break;
    }
    if (sub == SUB_COMPILE && vm_only_opt && !build_mode && !testing_flag) {
        fprintf(stderr, "error: %s is a VM option; use cccc run\n",
                vm_only_opt);
        usage(argv[0], 1);
    }
    if (sub != SUB_COMPILE && (preprocess_only || dump_expanded_only ||
                               print_tokens || output_ffi_decls || dump_ast)) {
        fprintf(stderr,
                "error: --emit belongs to a bare cccc, not cccc %s\n",
                subcommands[sub - 1].name);
        usage(argv[0], 1);
    }
    if (asm_only && sub != SUB_COMPILE) {
        fprintf(stderr, "error: -S belongs to a bare cccc compile\n");
        usage(argv[0], 1);
    }
    if (test_only_opt && !testing_flag) {
        fprintf(stderr, "error: %s needs --testing\n",
                test_only_opt);
        usage(argv[0], 1);
    }
    // If no input files, error (the REPL is the one mode that runs without one)
    if (input_files_count == 0 && !repl_mode) {
        fprintf(stderr, "error: no input files\n");
        usage((char *)argv[0], 1);
    }

    if (run_mode &&
        (repl_mode || build_mode || testing_mode || test_run_mode ||
         compile_format != COMPILE_NONE ||
         testing_backend == TESTING_BACKEND_NATIVE || preprocess_only ||
         dump_expanded_only || print_tokens || output_ffi_decls || dump_ast)) {
        fprintf(stderr, "error: cccc run runs the program in the VM; it "
                        "cannot be combined with repl, build, test, "
                        "--test-run, -c or --emit\n");
        usage(argv[0], 1);
    }

    if (test_run_mode) {
        // A VM smoke run before compiling needs a compile pipeline to slot
        // into; --testing is its own compile-then-run-tests pipeline.
        if (repl_mode || build_mode || testing_mode || disassemble ||
            preprocess_only || dump_expanded_only || print_tokens ||
            output_json || output_ffi_decls || dump_ast) {
            fprintf(stderr, "error: --test-run cannot be combined with "
                            "repl, build, test, -d, --emit, "
                            "-j, or other output modes\n");
            usage(argv[0], 1);
        }
        if (compile_format == COMPILE_NONE)
            compile_format = COMPILE_NATIVE;
        compile_only = 1;
        // The smoke run compiles with the safety bits; the native artifact is
        // built from the AST and carries none of them.
        flags |= test_run_flags;
    }

    if (freestanding && testing_mode) {
        fprintf(stderr, "error: --testing needs the library; "
                        "-ffreestanding cannot be used with it\n");
        usage(argv[0], 1);
    }

    if (testing_mode && testing_backend != TESTING_BACKEND_NATIVE &&
        compile_format != COMPILE_NONE) {
        fprintf(stderr, "error: --testing runs the suite and builds nothing; "
                        "--testing --native builds the test harness\n");
        usage(argv[0], 1);
    }

    if (testing_backend == TESTING_BACKEND_NATIVE) {
        // --testing --native serializes the [[cccc::test]] harness itself and
        // hands off to the host toolchain -- it's a compile-then-run
        // pipeline in the same spirit as a native build, not the
        // in-process cc_run_tests path --testing uses.
        if (build_mode || repl_mode ||
            (compile_format != COMPILE_NONE &&
             compile_format != COMPILE_NATIVE) ||
            disassemble || preprocess_only || dump_expanded_only ||
            print_tokens || output_json || output_ffi_decls || dump_ast) {
            fprintf(stderr,
                    "error: --testing --native cannot be combined with "
                    "build, --repl, --lowered, "
                    "-d, -E, -m, --ast, -j, -J, or other output modes\n");
            usage(argv[0], 1);
        }
        compile_format = COMPILE_NATIVE;
        compile_only   = 1;
    }

    if (watch) {
        // A file that carries its own [[cccc::build]] is rebuilt, not run.
        for (int i = 0; !build_mode && !run_mode && i < input_files_count;
             i++) {
            bool wants_test = false, wants_build = false;
            cc_scan_source_for_mode_attrs(input_files[i], &wants_test,
                                          &wants_build);
            build_mode = wants_build;
        }
        if ((testing_mode && testing_backend == TESTING_BACKEND_NATIVE) ||
            compile_format != COMPILE_NONE || disassemble ||
            preprocess_only || dump_expanded_only || print_tokens ||
            output_json || output_ffi_decls || dump_ast || vm_profile ||
            out_file) {
            fprintf(stderr,
                    "error: --watch runs or builds the program; it cannot be "
                    "combined with --testing --native, -c, -d, -E, -m, -p, "
                    "--ast, --vm-profile or -o\n");
            usage(argv[0], 1);
        }
        if (input_files_count == 0 && !repl_mode) {
            fprintf(stderr, "error: --watch needs an input file\n");
            usage(argv[0], 1);
        }
        if (watch_restart && (build_mode || repl_mode)) {
            fprintf(stderr, "error: --watch-restart applies to a run, not to "
                            "build or --repl\n");
            usage(argv[0], 1);
        }
        for (int i = 0; i < input_files_count; i++)
            if (!strcmp(input_files[i], "-")) {
                fprintf(stderr, "error: --watch cannot watch standard input\n");
                usage(argv[0], 1);
            }
    }

    if (preludes_count && (build_mode || skip_preprocess)) {
        fprintf(stderr, "error: --prelude and --prelude-std cannot be combined "
                        "with %s\n",
                build_mode ? "cccc build" : "-fno-preprocess");
        usage(argv[0], 1);
    }

    if (repl_mode) {
        // --repl is an interactive VM-only mode: it takes no input files and
        // is mutually exclusive with every other frontend/output/execution
        // mode (mirrors the build validation block below).
        if (input_files_count != 0) {
            fprintf(stderr, "error: --repl does not take input files\n");
            usage(argv[0], 1);
        }
        // An entry stops at its first error, so there is nothing to cap. A
        // config file's max-errors is ignored.
        if (max_errors_on_cli) {
            fprintf(stderr,
                    "error: --repl cannot be combined with --max-errors\n");
            usage(argv[0], 1);
        }
        if (build_mode || testing_mode || compile_format != COMPILE_NONE ||
            disassemble || preprocess_only || dump_expanded_only ||
            print_tokens || output_json || output_ffi_decls || dump_ast ||
            vm_profile) {
            fprintf(stderr,
                    "error: --repl cannot be combined with build, --testing, "
                    "-c, -d, "
                    "-E, -m, --ast, --vm-profile, or other output modes\n");
            usage(argv[0], 1);
        }
    }

    if (build_mode && cccc_build_parse_words(build_words_count, build_words,
                                             &build_opts))
        usage(argv[0], 1);
    if (build_mode) {
        // build runs the build script in the VM; the host runner compiles the
        // declared targets. VM-only and output modes do not apply here.
        if (compile_format != COMPILE_NONE || disassemble ||
            vm_profile || out_file || preprocess_only || dump_expanded_only ||
            print_tokens || output_json || output_ffi_decls || dump_ast) {
            fprintf(stderr,
                    "error: cccc build cannot be combined with VM/output options "
                    "(-c, -d, --vm-profile, -o, --emit, ...)\n");
            usage(argv[0], 1);
        }
        if (flags & CCCC_ENABLE_DEBUGGER) {
            fprintf(stderr, "error: cccc build cannot be combined with --debug\n");
            usage(argv[0], 1);
        }
    }

    if (preprocess_only && out_file && input_files_count > 1) {
        fprintf(stderr, "error: cannot specify -o with --emit=preprocessed and multiple input "
                        "files\n");
        usage(argv[0], 1);
    }

    // --deps-file only makes sense for a mode that opens the full set
    // of source and header files and then exits without running the VM: it is
    // read by src/cccc/build.c to invalidate a CcccExecutable's cache. `dump_
    // expanded_only` covers both -m and --lowered.
    if (deps_file && compile_format != COMPILE_NATIVE && !dump_expanded_only) {
        fprintf(stderr, "error: --deps-file requires a native build or "
                        "--emit=expanded, cbmc or lowered\n");
        usage(argv[0], 1);
    }

    if (cc_args_count && compile_format != COMPILE_NATIVE) {
        fprintf(stderr, "error: words after -- go to the host compiler and "
                        "need a native build (--testing needs --native)\n");
        usage(argv[0], 1);
    }

    if (compile_format == COMPILE_NATIVE) {
        if (preprocess_only || dump_expanded_only || print_tokens ||
            output_json || output_ffi_decls || dump_ast) {
            fprintf(stderr, "error: a native build cannot be combined with frontend "
                            "output modes\n");
            usage(argv[0], 1);
        }
        // -d/--entry only make sense against the VM's own pipeline.
        if (disassemble || entry_name) {
            fprintf(stderr, "error: a native build cannot be combined with VM "
                            "bytecode options\n");
            usage(argv[0], 1);
        }
        // a native build hands off to the host toolchain and cannot enforce the
        // VM-only flags -- warn and drop the bits instead of refusing.
        if (!test_run_mode)
            flags = strip_vm_flags(flags);
        if (ffi_allow_args_count || ffi_deny_args_count || disable_all_ffi ||
            ffi_errors_fatal || enable_ffi_type_checking) {
            fprintf(stderr, "error: a native build cannot be combined with CCCC FFI "
                            "policy options\n");
            usage(argv[0], 1);
        }
        if (native_object) {
            if (test_run_mode || testing_backend == TESTING_BACKEND_NATIVE) {
                fprintf(stderr, "error: -c produces no executable; it "
                                "cannot be combined with --test-run or "
                                "--testing --native\n");
                usage(argv[0], 1);
            }
            if (libs_count || lib_paths_count) {
                fprintf(stderr, "error: -c does not link; -l and -L are not "
                                "allowed\n");
                usage(argv[0], 1);
            }
            if (!out_file &&
                (input_files_count > 1 ||
                 (input_files_count == 1 && !strcmp(input_files[0], "-")))) {
                fprintf(stderr, "error: -c with several inputs or stdin "
                                "requires -o\n");
                usage(argv[0], 1);
            }
            if (!out_file && input_files_count == 1) {
                const char *in    = input_files[0];
                const char *slash = strrchr(in, '/');
                const char *base  = slash ? slash + 1 : in;
                const char *dot   = strrchr(base, '.');
                size_t      stem =
                    dot && dot != base ? (size_t)(dot - base) : strlen(base);
                out_file = malloc(stem + 3);
                snprintf(out_file, stem + 3, "%.*s.%c", (int)stem, base,
                         asm_only ? 's' : 'o');
            }
        }
        if (!out_file && testing_backend == TESTING_BACKEND_NATIVE) {
            out_file = make_tmp_path("");
            if (!out_file) {
                fprintf(stderr, "error: cannot create a temporary file\n");
                usage(argv[0], 1);
            }
            out_file_is_tmp = true;
        } else if (!out_file) {
            // Match cc/clang/gcc's a.out convention: a native build with no -o
            // builds ./a.out instead of erroring.
            out_file = strdup("a.out");
        }
    }

    // Dropped before parse, as for a native build.
    if (dump_expanded_only)
        flags = strip_vm_flags(flags);

    // Auto-enable the interactive debugger when running interactively, so a
    // fatal runtime error traps into the debugger instead of just exiting
    //. Excluded for --testing/--test/--test-suite since those
    // fork child processes (src/tests.c) that inherit the parent's TTY, and
    // an external test harness is expected to pass --no-debug-on-crash
    // itself if it invokes cccc directly.
    bool auto_debug_on_crash =
        !(flags & CCCC_ENABLE_DEBUGGER) && !(flags & CCCC_NO_DEBUG_ON_CRASH) &&
        !testing_mode && !build_mode && CCCC_ISATTY(CCCC_FILENO(stdin)) &&
        CCCC_ISATTY(CCCC_FILENO(stdout));
    if (auto_debug_on_crash)
        flags |= CCCC_ENABLE_DEBUGGER;

    VirtualMachine vm;
    cc_init(&vm, flags);
    vm.compiler.ms_extensions = ms_extensions;
    vm.compiler.freestanding  = freestanding;
    if (freestanding)
        cc_define(&vm, "__STDC_HOSTED__", "0");
    if (auto_debug_on_crash) {
        vm.dbg.crash_debug_auto = true;
        vm.dbg.frame_records_on = false; // restart/return need an explicit -g
    }
    vm.compiler.native_mode             = (compile_format == COMPILE_NATIVE);
    vm.compiler.cli_flags_mask          = cli_flags_mask;
    cc_safety_seed_canary(&vm);
    vm.compiler.vm_flags_ignored_in =
        compile_format == COMPILE_NATIVE ? "native"
        : dump_expanded_only ? (emit_generated_only ? "--emit=lowered"
                                : emit_cbmc         ? "--emit=cbmc"
                                                    : "--emit=expanded")
                             : NULL;
    vm.compiler.serializes_output =
        (compile_format == COMPILE_NATIVE || dump_expanded_only) &&
        !(testing_mode && testing_backend != TESTING_BACKEND_NATIVE);
    vm.compiler.compile_only            = compile_only;
    vm.compiler.asm_passthru            = asm_passthru;
    cc_tooling(&vm)->no_comptime             = no_comptime;
    vm.compiler.emit_generated_only     = (bool)emit_generated_only;
    vm.compiler.emit_cbmc               = (bool)emit_cbmc;
    if (emit_cbmc)
        cc_define(&vm, "__CPROVER__", "1");
    vm.compiler.entry_name       = (char *)entry_name;
    vm.compiler.test.testing_mode     = (bool)testing_mode;
    vm.compiler.test.entry_optional   = (bool)build_mode;
    init_mode_macros(&vm, build_mode     ? "__CCCC_BUILD_MODE__"
                          : testing_mode ? "__CCCC_TEST_MODE__"
                                         : NULL);
    vm.compiler.diagnostic_json = output_json;
    if (warning_record && testing_mode)
        vm.compiler.warning_record = warning_record;
    else if (warning_record)
        load_shown_warnings(&vm, warning_record);
    vm.disable_all_ffi          = disable_all_ffi;
    cc_tooling(&vm)->comptime_allow           = comptime_allow_mask;
    if (sandbox) {
        if (allow_url) {
            fprintf(stderr, "error: --sandbox cannot be combined with "
                            "--allow-url (the sandbox has no network)\n");
            exit(1);
        }
        const char **sb_reads  = NULL;
        int          sb_nreads = 0;
        sandbox_collect_reads(&sb_reads, &sb_nreads, inc_paths,
                              inc_paths_count);
        sandbox_collect_reads(&sb_reads, &sb_nreads, lib_paths,
                              lib_paths_count);
        for (int i = 0; i < sandbox_reads_count; i++)
            if (access(sandbox_reads[i], F_OK) != 0)
                fprintf(stderr, "warning: --sandbox-read: %s: %s\n",
                        sandbox_reads[i], strerror(errno));
        sandbox_collect_reads(&sb_reads, &sb_nreads, sandbox_reads,
                              sandbox_reads_count);
        for (int i = 0; i < sandbox_execs_count; i++)
            if (access(sandbox_execs[i], F_OK) != 0)
                fprintf(stderr, "warning: --sandbox-exec: %s: %s\n",
                        sandbox_execs[i], strerror(errno));
        bool sb_toolchain =
            compile_format == COMPILE_NATIVE || build_mode || asm_passthru;
        char *sb_cc = !sb_toolchain ? NULL
                      : build_mode
                          ? (build_opts.cross_cc && *build_opts.cross_cc
                                ? strdup(build_opts.cross_cc)
                                                   : cccc_find_build_cc())
                          : cccc_find_native_cc();
        CcccSandboxPaths sb_paths = {
            .out_file    = out_file,
            .default_out = !out_file && compile_format != COMPILE_NONE,
            .deps_file   = deps_file,
#ifdef CCCC_HAS_CURL
            .url_cache_dir = url_cache_dir,
#endif
            .build_out_dir =
                build_mode ? (build_opts.out_dir ? build_opts.out_dir : "build")
                       : NULL,
            .build_cache     = build_opts.build_cache && *build_opts.build_cache
                                   ? build_opts.build_cache
                                   : NULL,
            .self            = sandbox_self_path(argv[0]),
            .read_paths      = sb_reads,
            .read_count      = sb_nreads,
            .inputs          = input_files,
            .inputs_count    = input_files_count,
            .cc_args         = cc_args,
            .cc_args_count   = cc_args_count,
            .exec_paths      = sandbox_execs,
            .exec_count      = sandbox_execs_count,
            .toolchain       = sb_toolchain,
            .exec_output =
                testing_mode && testing_backend == TESTING_BACKEND_NATIVE,
            .cc = sb_cc,
        };
        char sb_err[512];
        if (!cccc_sandbox_enter(&sb_paths, sb_err, sizeof sb_err)) {
            fprintf(stderr, "error: --sandbox unavailable: %s\n", sb_err);
            exit(1);
        }
        free((void *)sb_paths.self);
        free(sb_cc);
        free(sb_reads);
    }
    vm.ffi_errors_fatal         = ffi_errors_fatal;
    vm.enable_ffi_type_checking = enable_ffi_type_checking;
    if (vm_profile) {
        cc_vm_profile_enable(&vm);
        profile_ctx.mode = compile_format == COMPILE_NATIVE      ? "native"
                           : compile_format == COMPILE_GENERATED ? "generated"
                           : dump_expanded_only                  ? "expand"
                                                                 : "source";
        profile_ctx.input =
            input_files_count == 1 ? input_files[0] : "multiple";
        profile_ctx.text = vm_profile_text;
        profile_ctx.json = output_json;
    }
    for (int i = 0; i < ffi_allow_args_count; i++)
        configure_ffi_name_list(&vm, ffi_allow_args[i], cc_ffi_allow);
    for (int i = 0; i < ffi_deny_args_count; i++)
        configure_ffi_name_list(&vm, ffi_deny_args[i], cc_ffi_deny);

    if (verbose)
        vm.debug_vm = 1;

    // If the only input file is "-", read stdin into a temporary file and
    // replace it
    if (input_files_count == 1 &&
        strncmp(input_files[0], "-", sizeof("-")) == 0) {
        char *tmp = read_stdin_to_tmp();
        if (!tmp) {
            fprintf(stderr,
                    "error: failed to read stdin into temporary file\n");
            exit_code = 1;
            goto BAIL;
        }
        free((void *)input_files[0]);
        input_files[0] = tmp;
    }

    // Configure #embed limits if specified
    if (embed_limit > 0) {
        vm.compiler.embed_limit = embed_limit;
        vm.compiler.embed_hard_limit =
            embed_limit; // Use same value for both warnings
    }
    if (embed_hard_error) {
        vm.compiler.embed_hard_error = true;
    }

    if (macro_recursion_limit >= 0)
        vm.compiler.comptime.macro_recursion_limit = macro_recursion_limit;

    // Apply --std=<standard> if specified, then re-emit std macros
    if (std_arg) {
        CStdVersion ver    = CCCC_STD_C17;
        bool        is_gnu = true;
        const char *s      = std_arg;
        // Consume optional "gnu" / "c" prefix
        if (strncmp(s, "gnu", 3) == 0) {
            is_gnu  = true;
            s      += 3;
        } else if (s[0] == 'c') {
            is_gnu  = false;
            s      += 1;
        } else {
            fprintf(stderr, "error: unknown C standard '%s'\n", std_arg);
            usage(argv[0], 1);
        }
        // Map suffix to version
        if (strcmp(s, "89") == 0 || strcmp(s, "90") == 0) {
            ver = CCCC_STD_C89;
        } else if (strcmp(s, "99") == 0) {
            ver = CCCC_STD_C99;
        } else if (strcmp(s, "11") == 0) {
            ver = CCCC_STD_C11;
        } else if (strcmp(s, "17") == 0 || strcmp(s, "18") == 0) {
            ver = CCCC_STD_C17;
        } else if (strcmp(s, "23") == 0 || strcmp(s, "2x") == 0) {
            ver = CCCC_STD_C23;
        } else {
            fprintf(stderr, "error: unknown C standard '%s'\n", std_arg);
            usage(argv[0], 1);
        }
        vm.compiler.c_std     = ver;
        vm.compiler.c_std_gnu = is_gnu;
        define_std_macros(&vm);
    }

    // Enable error collection for better error reporting
#ifdef CCCC_HAS_CURL
    if (url_cache_dir) {
        vm.compiler.url_cache_dir = url_cache_dir;
    }
    if (url_cache_clear) {
        clear_url_cache(&vm);
    }
    if (url_timeout > 0) {
        vm.compiler.url_timeout = url_timeout;
    }
    if (url_max_size > 0) {
        vm.compiler.url_max_size = url_max_size;
    }
#endif
    cc_tooling(&vm)->allow_url = allow_url;

    vm.warnings_as_errors = warnings_as_errors;
    // -fthread-safety implicitly enables the discarded-qualifiers warning so
    // _Atomic cast stripping is diagnosed without requiring -Wall.
    if (flags & CCCC_THREAD_SAFETY)
        warnings |= CCCC_WARN_DISCARDED_QUALIFIERS;
    if (no_warnings)
        warnings = 0;
    vm.compiler.warnings          = warnings;
    vm.compiler.warning_errors    = warning_errors;
    vm.compiler.warning_no_errors = warning_no_errors;

    // Plugins compile with the inputs but are not inputs: they never name the
    // output and do not count toward "one file".
    unit_inputs =
        calloc(input_files_count + plugins_count + 1, sizeof(*unit_inputs));
    if (input_files_count)
        memcpy(unit_inputs, input_files,
               sizeof(*unit_inputs) * input_files_count);
    int plugin_inputs = 0;
    for (int i = 0; i < plugins_count; i++) {
        char *path = resolve_plugin(plugins[i], inc_paths, inc_paths_count);
        if (path && repl_mode) {
            // A session has no inputs; the plugin is its first line.
            preludes = realloc(preludes,
                               sizeof(*preludes) * (preludes_count + 1));
            preludes[preludes_count++] = forced_include_line(path, false);
            free(path);
        } else if (path) {
            unit_inputs[input_files_count + plugin_inputs++] = path;
        } else if (bundled_plugin(plugins[i]) &&
                   (build_mode || skip_preprocess)) {
            // Neither would check the program.
            fprintf(stderr, "error: --plugin=%s cannot be used with %s\n",
                    plugins[i],
                    build_mode ? "cccc build" : "-fno-preprocess");
            exit_code = 1;
            goto BAIL;
        } else if (bundled_plugin(plugins[i])) {
            preludes = realloc(preludes,
                               sizeof(*preludes) * (preludes_count + 1));
            preludes[preludes_count++] =
                forced_include_line(bundled_plugin(plugins[i]), true);
        } else {
            fprintf(stderr, "error: plugin '%s' not found\n", plugins[i]);
            exit_code = 1;
            goto BAIL;
        }
    }
    unit  = calloc(1, sizeof *unit);
    *unit = (CcUnit){
        .inputs          = unit_inputs,
        .ninputs         = input_files_count + plugin_inputs,
        .include_dirs    = inc_paths,
        .ninclude_dirs   = inc_paths_count,
        .defines         = defines,
        .ndefines        = defines_count,
        .undefs          = undefs,
        .nundefs         = undefs_count,
        .preludes        = preludes,
        .npreludes       = preludes_count,
        .skip_preprocess = skip_preprocess,
        .testing         = testing_mode,
        .building        = build_mode,
    };

    if (repl_mode) {
        // Interactive read-eval-print loop: persistent VM, no input file.
        // See src/cccc/repl.c for the session driver.
        if (macro_recursion_limit >= 0)
            vm.compiler.comptime.macro_recursion_limit = macro_recursion_limit;
        cc_load_stdlib(&vm);
        cc_unit_apply_options(&vm, unit);
        vm.compiler.skip_preprocess = skip_preprocess;
        take_libc_request(&vm, libs, &libs_count, freestanding);
        if (load_requested_libraries(&vm, libs, libs_count, lib_paths,
                                     lib_paths_count) != 0) {
            exit_code = 1;
            goto BAIL;
        }
        if (libs_count > 0) {
            repl_libs            = libs;
            repl_libs_count      = libs_count;
            repl_lib_paths       = lib_paths;
            repl_lib_paths_count = lib_paths_count;
            vm.compiler.extern_link_hook = repl_link_externs;
        }
        if (watch) {
            // :load adds the files to watch; a save is applied at the prompt.
            CcWatchOptions watch_opts = {
                .debounce_ms = watch_debounce,
                .argv        = (char **)orig_argv,
                .on_change   = cc_watch_notify,
            };
            watch_begin(&vm, &watch_opts, watch_paths, watch_paths_count,
                        watch_ignores, watch_ignores_count);
        }
        exit_code = cc_run_repl(&vm, (const char *const *)preludes,
                                preludes_count);
        goto BAIL;
    }

    vm.collect_errors = true;
    vm.max_errors     = max_errors;
    jmp_buf err_buf;
    vm.error_jmp_buf = &err_buf;

    // Set up error handling with setjmp/longjmp
    if (setjmp(err_buf) != 0) {
        // Error occurred during compilation
        cc_print_all_errors(&vm);
        exit_code =
            vm.dbg.host_fault_signal ? 128 + vm.dbg.host_fault_signal : 1;
        goto BAIL;
    }

    // CCCC's standard headers resolve from the embedded table
    // (src/core/std_table.c), not from an -I entry; see docs/headers.md.
    cc_unit_setup(&vm, unit);
    if (cc_unit_preprocess(&vm, unit)) {
        exit_code = 1;
        goto BAIL;
    }

    // If -E flag is set, output preprocessed source and exit
    if (preprocess_only) {
        for (int i = 0; i < input_files_count; i++) {
            FILE *f = out_file ? fopen(out_file, "w") : stdout;
            if (!f) {
                fprintf(stderr, "error: failed to open output file %s\n",
                        out_file);
                exit_code = 1;
                goto BAIL;
            }

            cc_output_preprocessed(f, &vm, unit->tokens[i]);
            if (f != stdout)
                fclose(f);
        }
        cc_print_all_errors(&vm);
        if (vm.error_count > 0)
            exit_code = 1;
        goto BAIL;
    }

    if (cc_unit_parse(&vm, unit)) {
        exit_code = 1;
        goto BAIL;
    }

    // --deps-file: every real on-disk file the front end opened is now
    // recorded in vm.compiler.input_files. Write the make-style rule before
    // handing off to the backend; a front-end error above bails first, so a
    // stale deps file is never left claiming a build that did not complete.
    if (deps_file) {
        const char *deps_target = out_file ? out_file : "a.out";
        if (!write_deps_file(deps_file, deps_target, vm.compiler.input_files)) {
            exit_code = 1;
            goto BAIL;
        }
    }

    // For --ffi-decls, emit parsed function/struct/enum declarations. We
    // don't need to link (especially useful for header files without main()).
    if (output_ffi_decls) {
        // Link programs, but don't fail if linking fails (e.g., no main() in
        // header file)
        Obj *merged_prog = cc_link_progs(&vm, unit->progs, input_files_count);
        if (!merged_prog && input_files_count == 1) {
            // If linking failed and we have a single file, just use that file's
            // AST
            merged_prog = unit->progs[0];
        } else if (!merged_prog) {
            fprintf(stderr, "error: failed to link programs for JSON output\n");
            exit_code = 1;
            goto BAIL;
        }

        FILE *f = out_file ? fopen(out_file, "w") : stdout;
        if (!f) {
            fprintf(stderr, "error: failed to open output file %s\n", out_file);
            exit_code = 1;
            goto BAIL;
        }
        cc_output_json(f, merged_prog);
        if (f != stdout)
            fclose(f);
        goto BAIL;
    }

    if (cc_unit_link(&vm, unit, dump_expanded_only)) {
        exit_code = 1;
        goto BAIL;
    }
    Obj *merged_prog = unit->prog;

    // If -m/--dump-expanded (or --lowered) is set, output
    // macro-expanded/serialized source and exit.
    if (dump_expanded_only) {
        // --lowered defaults its output file the same way a native build
        // does (a.out), unlike plain -m which still falls back to stdout
        // when -o is omitted.
        if (compile_format == COMPILE_GENERATED && !out_file)
            out_file = strdup("a.gen.c");
        FILE *f = out_file ? fopen(out_file, "w") : stdout;
        if (!f) {
            fprintf(stderr, "error: failed to open output file %s\n", out_file);
            exit_code = 1;
            goto BAIL;
        }
        // this path (-m / --lowered) bails out before cc_compile
        // ever runs, so vm.compiler.globals still holds whatever the *last*
        // TU's own parse() call left it as (each TU's parse() resets it to
        // that TU's own list -- see comment in parse), not the
        // full merged, multi-TU program. serialize_find_global()
        // (src/core/serialize_decl.c) scans this list to resolve a Relocation's
        // target (e.g. a function pointer in a static const vtable
        // initializer, `.open = none_open`), so a target defined in an
        // earlier TU than the one holding the initializer was reported as
        // an unresolved relocation even though it's really just not merged
        // in yet. Mirrors bytecode.c's own `vm->compiler.globals = prog`
        // assignment (the a native build path, which runs cc_compile() first
        // and already sees the merged list) for the same reason.
        vm.compiler.globals = merged_prog;
        cc_serialize_program(f, &vm, merged_prog, emit_generated_only, false);
        // as above (cc_native_build) -- a warning queued by
        // cc_serialize_program() itself (e.g. CCCC_WARN_NATIVE_NAME_COLLISION)
        // is otherwise silently dropped, since this path bails out to BAIL
        // right after without ever reaching the later cc_has_errors()/
        // warning_count checkpoints. BAIL itself never reprints vm.errors
        // (cc_destroy() below it just frees the parser arena vm.errors
        // lives in), so the clear here is for symmetry with every other
        // checkpoint's print+clear pairing, not strictly required.
        if (cc_has_errors(&vm) || vm.warning_count > 0) {
            cc_print_all_errors(&vm);
            if (cc_has_errors(&vm))
                exit_code = 1;
            cc_clear_errors(&vm);
        }
        if (f != stdout) {
            fclose(f);
            // don't advertise a written file when serialization
            // errored -- what's on disk is partial or empty.
            if (compile_format == COMPILE_GENERATED && exit_code == 0)
                fprintf(stderr, "Generated C written to %s\n", out_file);
        }
        goto BAIL;
    }

    // Merge libraries requested via #pragma cccc link(...) into the
    // -l/--library list, so they get FFI-resolved (and, for a native build,
    // linked) the same as -l. Copies are made so `libs[]` and
    // vm.compiler.pragma_link_libs each own their own strings (both are freed
    // independently at cleanup).
    take_libc_request(&vm, libs, &libs_count, freestanding);
    if (vm.compiler.libc_requested && !native_object)
        cc_bind_libc_program(&vm, merged_prog, NULL);
    for (int i = 0; !native_object && i < vm.compiler.pragma_link_libs.len;
         i++) {
        // libc binds name by name below, so a name it lacks is undefined only
        // where it is used.
        if (!strcmp(vm.compiler.pragma_link_libs.data[i], "c")) {
            if (!freestanding || vm.compiler.libc_requested)
                cc_bind_libc_program(&vm, merged_prog, NULL);
            continue;
        }
        libs               = realloc(libs, sizeof(*libs) * (libs_count + 1));
        libs[libs_count++] = strdup(vm.compiler.pragma_link_libs.data[i]);
    }

    if (libs_count > 0)
        register_dynamic_externs(&vm, merged_prog);
    // A freestanding program sees a library's function only once the library
    // has loaded, which must happen before code generation looks it up.
    if (freestanding && libs_count > 0 && compile_format != COMPILE_NATIVE &&
        load_requested_libraries(&vm, libs, libs_count, lib_paths,
                                 lib_paths_count) != 0) {
        exit_code = 1;
        goto BAIL;
    }

    if (print_tokens) {
        for (int i = 0; i < input_files_count; i++) {
            printf("=== Tokens for %s ===\n", input_files[i]);
            cc_print_tokens(unit->tokens[i]);
            printf("\n");
        }
        goto BAIL;
    }

    if (dump_ast) {
        FILE *f = out_file ? fopen(out_file, "w") : stdout;
        if (!f) {
            fprintf(stderr, "error: failed to open output file %s\n", out_file);
            exit_code = 1;
            goto BAIL;
        }
        if (output_json)
            cc_dump_ast_json(f, merged_prog, verbose);
        else
            cc_dump_ast(f, merged_prog, verbose);
        if (f != stdout)
            fclose(f);
        goto BAIL;
    }

    // Compile the merged program
    cc_compile(&vm, merged_prog);

    // Code generation can also warn.
    if (cc_has_errors(&vm)) {
        cc_print_all_errors(&vm);
        exit_code = 1;
        goto BAIL;
    }
    if (vm.warning_count > 0) {
        cc_print_all_errors(&vm);
        cc_clear_errors(&vm);
    }

    // --test-run: smoke-test the program in a forked child (cc_run mutates
    // guest globals, and the native build below must see them untouched).
    if (test_run_mode) {
        int    prog_argc = 0;
        char **prog_argv =
            build_source_argv(&prog_argc, argc, argv, argc, -1);
        pid_t pid = fork();
        if (pid < 0) {
            fprintf(stderr, "error: --test-run: fork failed: %s\n",
                    strerror(errno));
            exit_code = 1;
            goto BAIL;
        }
        if (pid == 0) {
            alarm(test_timeout > 0 ? (unsigned)test_timeout : 30);
            vm.fault_ends_process = true;
            int rc = cc_run(&vm, prog_argc, prog_argv);
            fflush(NULL); // _exit() would drop the violation report
            _exit(rc);
        }
        int  status = 0;
        bool ok     = false;
        if (cc_wait_resume(pid, &status, 0) < 0) {
            fprintf(stderr, "error: --test-run: lost the VM smoke test "
                            "process -- refusing to compile\n");
        } else if (WIFSIGNALED(status)) {
            fprintf(stderr,
                    "error: --test-run: program terminated by signal %d (%s) "
                    "under the VM smoke test -- refusing to compile\n",
                    WTERMSIG(status), strsignal(WTERMSIG(status)));
        } else if (WIFEXITED(status) && WEXITSTATUS(status) == 255) {
            // 255 is the VM's exit status for a detected safety violation.
            fprintf(stderr, "error: --test-run: safety violation detected "
                            "under the VM smoke test -- refusing to compile\n");
        } else {
            // Any other exit status passes: a program may return nonzero
            // legitimately.
            ok = WIFEXITED(status);
            if (!ok)
                fprintf(stderr, "error: --test-run: program did not exit "
                                "cleanly under the VM smoke test -- refusing "
                                "to compile\n");
        }
        free(prog_argv);
        if (!ok) {
            exit_code = 1;
            goto BAIL;
        }
    }

    // -c/--compile: hand off to native (or serialize generated C) and exit.
    // This runs BEFORE the legacy bare "-o with no -c" error branch below so
    // a native build can short-circuit out of the VM runtime path. The order is
    // also the fix for: previously `compile_only` short-circuited
    // at `goto BAIL;` before that branch, silently swallowing `-c -o <file>`.
    // --testing --native skips cc_run_tests entirely -- there's no in-process
    // harness to run against; control falls through to the
    // compile_format == COMPILE_NATIVE dispatch below, which serializes the
    // [[cccc::test]] harness itself into the generated C.
    if (testing_mode && testing_backend != TESTING_BACKEND_NATIVE) {
        CcTestOptions test_opts = {
            .test_glob    = test_glob,
            .suite_filter = suite_filter,
            .list_only    = (bool)list_tests,
            .fail_fast    = (bool)fail_fast,
            .test_timeout = test_timeout,
            .format       = test_format,
        };

        exit_code = cc_run_tests(&vm, merged_prog, &test_opts);
        goto BAIL;
    }

    if (build_mode) {
        // main, if present, is simply ignored under build
        // cc_run_build() below never calls it, only the resolved build
        // entry/factory. This lets a single file carry both a runnable
        // main() and its own build recipe (see docs/build.md).
        CcNativeCompileArgs build_defaults = {
            .inc_paths           = inc_paths,
            .inc_paths_count     = inc_paths_count,
            .lib_paths           = lib_paths,
            .lib_paths_count     = lib_paths_count,
            .libs                = libs,
            .libs_count          = libs_count,
            .defines             = defines,
            .defines_count       = defines_count,
            .undefs              = undefs,
            .undefs_count        = undefs_count,
            .std_arg             = std_arg,
        };
        build_opts.verbose         = verbose;
        build_opts.defaults        = &build_defaults;
        build_opts.user_args       = (dashdash >= 0 && dashdash + 1 < argc)
                                         ? argv + dashdash + 1
                                         : NULL;
        build_opts.user_args_count = (dashdash >= 0 && dashdash + 1 < argc)
                                         ? argc - dashdash - 1
                                         : 0;
        build_opts.argv0           = argv[0];

        CcWatchOptions watch_opts = {
            .debounce_ms = watch_debounce,
            .clear       = watch_clear,
            .argv        = (char **)orig_argv,
        };
        if (watch) {
            watch_begin(&vm, &watch_opts, watch_paths, watch_paths_count,
                        watch_ignores, watch_ignores_count);
            cc_watch_exclude(build_opts.out_dir ? build_opts.out_dir : "build");
            build_opts.watch = true;
        }

        int build_code = cc_run_build(&vm, merged_prog, &build_opts);
        if (build_code != 0)
            exit_code = build_code;
        if (watch) {
            cc_watch_arm();
            fflush(NULL);
            fprintf(stderr, "watch: %d files; waiting for changes\n",
                    cc_watch_file_count());
            cc_watch_wait();
            cc_watch_reexec();
        }

        goto BAIL;
    }

    if (compile_format == COMPILE_NATIVE) {
        if (testing_backend == TESTING_BACKEND_NATIVE) {
            // The generated harness supplies its own main(); a test file
            // that defines one too would collide (mirrors the build
            // check above).
            for (Obj *o = merged_prog; o; o = o->next) {
                if (o->is_function && o->name && strcmp(o->name, "main") == 0) {
                    fprintf(stderr,
                            "error: --testing --native: input must not define "
                            "main() -- the generated harness supplies its "
                            "own\n");
                    exit_code = 1;
                    goto BAIL;
                }
            }
            // v1 scope cuts, refused with a clear diagnostic rather
            // than silently mis-serialized: [[cccc::test_setup/teardown]]
            // hooks have no fork-safe native equivalent (a `once` hook
            // exists precisely so a mutation outlives one test, which
            // can't work once each test is its own forked child), and a
            // negative test's ([[cccc::test(error=...)]] /
            // expect_compile_error=) body is the parser's error-recovery
            // AST for source that was never meant to compile cleanly --
            // not something safe to hand to a real host compiler. Both are
            // narrow in practice (7 and 4 files respectively in this
            // repo's own suite corpus) and stay on --testing.
            if (vm.compiler.test.test_setups) {
                fprintf(stderr,
                        "error: --testing --native: [[cccc::test_setup]] / "
                        "[[cccc::test_teardown]] hooks are not supported "
                        "-- use --testing\n");
                exit_code = 1;
                goto BAIL;
            }
            for (TestFnRecord *r = vm.compiler.test.test_fns; r; r = r->next) {
                if (r->error_pat || r->expect_compile_error) {
                    fprintf(stderr,
                            "error: --testing --native: negative test '%s' "
                            "(error=/expect_compile_error=) is not "
                            "supported -- use --testing\n",
                            r->display_name ? r->display_name : r->name);
                    exit_code = 1;
                    goto BAIL;
                }
            }
            if (!vm.compiler.test.test_fns) {
                fprintf(stderr, "error: --testing --native: no [[cccc::test]] "
                                "functions found in any input file\n");
                exit_code = 1;
                goto BAIL;
            }
            vm.compiler.test.test_format = test_format;
        }
        // a native build defaults out_file to "a.out" above, so exe_path is
        // always a non-NULL path here.
        CcNativeBuild native = {
            .out           = out_file,
            .include_dirs  = inc_paths,
            .ninclude_dirs = inc_paths_count,
            .lib_dirs      = lib_paths,
            .nlib_dirs     = lib_paths_count,
            .libs          = libs,
            .nlibs         = libs_count,
            .cc_args       = cc_args,
            .ncc_args      = cc_args_count,
            .defines       = defines,
            .ndefines      = defines_count,
            .undefs        = undefs,
            .nundefs       = undefs_count,
            .std           = std_arg,
            .test_harness  = testing_backend == TESTING_BACKEND_NATIVE,
            .object_only   = native_object,
            .asm_only      = asm_only,
        };
        exit_code = cc_native_build(&vm, merged_prog, &native);
        if (exit_code == 0 && testing_backend == TESTING_BACKEND_NATIVE) {
            // execvp searches PATH for a slash-less name.
            size_t exe_len = strlen(out_file) + 3;
            char  *exe     = malloc(exe_len);
            snprintf(exe, exe_len, "%s%s", strchr(out_file, '/') ? "" : "./",
                     out_file);
            char *run_args[8];
            char *own[3] = {NULL, NULL, NULL};
            int   nargs  = 0;
            run_args[nargs++] = exe;
            if (test_glob) {
                size_t n = strlen(test_glob) + 8;
                own[0]   = malloc(n);
                snprintf(own[0], n, "--test=%s", test_glob);
                run_args[nargs++] = own[0];
            }
            if (suite_filter) {
                size_t n = strlen(suite_filter) + 14;
                own[1]   = malloc(n);
                snprintf(own[1], n, "--test-suite=%s", suite_filter);
                run_args[nargs++] = own[1];
            }
            if (fail_fast)
                run_args[nargs++] = "--fail-fast";
            if (list_tests)
                run_args[nargs++] = "--list-tests";
            if (test_timeout > 0) {
                own[2] = malloc(32);
                snprintf(own[2], 32, "--test-timeout=%d", test_timeout);
                run_args[nargs++] = own[2];
            }
            run_args[nargs] = NULL;
            exit_code       = run_argv(run_args);
            for (int k = 0; k < 3; k++)
                free(own[k]);
            free(exe);
        }
        if (out_file_is_tmp)
            unlink(out_file);
        goto BAIL;
    }

    if (load_requested_libraries(&vm, libs, libs_count, lib_paths,
                                 lib_paths_count) != 0) {
        exit_code = 1;
        goto BAIL;
    }
    if (verify_dynamic_externs(&vm) != 0) {
        exit_code = 1;
        goto BAIL;
    }
    cc_patch_cdata_relocs(&vm);

    if (disassemble) {
        cc_disassemble(&vm);
        goto BAIL;
    }

    if (out_file) {
        // The VM modes write no artifact, so -o has nothing to name.
        fprintf(stderr, "error: -o needs a bare compile, -c, -S or --lowered; "
                        "cccc %s writes no file\n",
                sub == SUB_COMPILE ? "-E/-m/-a/-p/-J" : subcommands[sub - 1].name);
        exit_code = 1;
        goto BAIL;
    }

    // Run the program. If "--" was given, forward only args after it. The run
    // and debug subcommands pass nothing without it; a bare invocation passes
    // all positional args.
    int  prog_argc = 0;
    bool sources_only = dashdash < 0 && (sub == SUB_RUN || sub == SUB_DEBUG);
    char **prog_argv = build_source_argv(&prog_argc, argc, argv,
                                         sources_only ? argc : optind, dashdash);
    if (watch) {
        if (testing_flag)
            build_watch_gate_argv(argc, argv, getopt_argc);
        CcWatchOptions watch_opts = {
            .debounce_ms = watch_debounce,
            .restart     = watch_restart,
            .clear       = watch_clear,
            .argv        = (char **)orig_argv,
            .on_change   = cc_watch_notify,
            .gate        = testing_flag ? watch_gate : NULL,
        };
        watch_begin(&vm, &watch_opts, watch_paths, watch_paths_count,
                    watch_ignores, watch_ignores_count);
    }
    if (vm_profile) {
        profile_ctx.ran      = true;
        vm.on_guest_exit     = report_vm_profile_on_exit;
        vm.on_guest_exit_ctx = &profile_ctx;
    }
    vm.fault_ends_process = true;
    vm.on_fault_exit      = watch ? watch_after_run : NULL;
    exit_code      = cc_run(&vm, prog_argc, prog_argv);
    vm_profile_ran = 1;
    free(prog_argv);
    if (watch)
        watch_after_run(exit_code);

BAIL:
    // A compile error (or a failed build) under --watch waits for the fix.
    if (watch && !cc_watch_active()) {
        CcWatchOptions watch_opts = {
            .debounce_ms = watch_debounce,
            .clear       = watch_clear,
            .argv        = (char **)orig_argv,
        };
        watch_begin(&vm, &watch_opts, watch_paths, watch_paths_count,
                    watch_ignores, watch_ignores_count);
        for (int i = 0; i < input_files_count; i++)
            cc_watch_add(input_files[i]);
        cc_watch_arm();
        fflush(NULL);
        fprintf(stderr, "watch: %s with %d; waiting for changes\n",
                testing_mode ? "tests finished" : "failed", exit_code);
        cc_watch_wait();
        cc_watch_reexec();
    }
    if (vm_profile) {
        profile_ctx.ran = vm_profile_ran;
        if (vm_profile_ran ||
            ((compile_format == COMPILE_NATIVE || dump_expanded_only) &&
             exit_code == 0))
            exit_code = report_vm_profile(&vm, &profile_ctx, exit_code);
    }
    cc_destroy(&vm);
    if (unit) {
        // The Objs are arena-allocated and freed by cc_destroy().
        free(unit->tokens);
        free(unit->progs);
        free(unit);
    }
    if (out_file)
        free(out_file);
    free(deps_file);
    if (inc_paths) {
        for (int i = 0; i < inc_paths_count; i++)
            free((void *)inc_paths[i]);
        free(inc_paths);
    }
    if (lib_paths) {
        for (int i = 0; i < lib_paths_count; i++)
            free((void *)lib_paths[i]);
        free(lib_paths);
    }
    if (libs) {
        for (int i = 0; i < libs_count; i++)
            free((void *)libs[i]);
        free(libs);
    }
    if (ffi_allow_args) {
        for (int i = 0; i < ffi_allow_args_count; i++)
            free((void *)ffi_allow_args[i]);
        free(ffi_allow_args);
    }
    if (ffi_deny_args) {
        for (int i = 0; i < ffi_deny_args_count; i++)
            free((void *)ffi_deny_args[i]);
        free(ffi_deny_args);
    }
    if (defines) {
        for (int i = 0; i < defines_count; i++)
            free((void *)defines[i]);
        free(defines);
    }
    if (undefs) {
        for (int i = 0; i < undefs_count; i++)
            free((void *)undefs[i]);
        free(undefs);
    }
    if (input_files) {
        for (int i = 0; i < input_files_count; i++)
            free((void *)input_files[i]);
        free(input_files);
    }
    for (int i = 0; i < plugins_count; i++) {
        free((void *)plugins[i]);
        if (unit_inputs)
            free((void *)unit_inputs[input_files_count + i]);
    }
    free(plugins);
    free(unit_inputs);
    for (int i = 0; i < preludes_count; i++)
        free(preludes[i]);
    free(preludes);
    free(build_words);
    free(build_opts.build_options);
    free(build_opts.target_names);
    for (int i = 0; i < build_opts.tool_allow_count; i++)
        free((void *)build_opts.tool_allow[i]);
    free(build_opts.tool_allow);
    return exit_code;
}
