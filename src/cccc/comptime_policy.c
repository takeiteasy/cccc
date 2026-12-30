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

// Maps native function names to the capability class comptime needs for them.
// A name no table lists is denied until --comptime-allow=all, so a newly
// registered binding fails closed (tests/host/test_comptime_policy.c checks
// every registered name is listed).

#include "comptime_policy.h"
#include "tooling.h"
#include <ctype.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

static const char *const FS_NAMES[] = {
    "__builtin_unit_add_pass_source",
    "__builtin_unit_add_source",
    "__builtin_unit_add_source_text",
    "__builtin_unit_compile",
    "__builtin_unit_option",
    "fgetws",
    "clearerr",
    "fclose",
    "feof",
    "ferror",
    "fgetc",
    "fgetpos",
    "fgets",
    "fopen",
    "fread",
    "freopen",
    "fscanf",
    "fseek",
    "fsetpos",
    "ftell",
    "getc",
    "getchar",
    "remove",
    "rename",
    "rewind",
    "scanf",
    "setbuf",
    "setvbuf",
    "tmpfile",
    "tmpnam",
    "ungetc",
    "vfscanf",
    "vscanf",
    "open",
    "openat",
    "creat",
    "fcntl",
    "read",
    "write",
    "pread",
    "pwrite",
    "close",
    "lseek",
    "dup",
    "dup2",
    "pipe",
    "fsync",
    "fdatasync",
    "ftruncate",
    "truncate",
    "isatty",
    "access",
    "unlink",
    "rmdir",
    "chdir",
    "fchdir",
    "getcwd",
    "link",
    "symlink",
    "readlink",
    "chown",
    "fchown",
    "stat",
    "fstat",
    "lstat",
    "fstatat",
    "chmod",
    "fchmod",
    "mkdir",
    "mkfifo",
    "umask",
    "opendir",
    "fdopendir",
    "readdir",
    "closedir",
    "rewinddir",
    "dirfd",
    "mkstemp",
    "mkdtemp",
    "realpath",
    "getline",
    "getdelim",
    "fileno",
    "fdopen",
    "pathconf",
    "fpathconf",
    "ftw",
    "nftw",
    "scandir",
    "glob",
};

static const char *const DLOPEN_NAMES[] = {
    "dlclose",
    "dlopen",
    "dlsym",
};

// Process-wide state: running commands, the environment, and exit handlers
// that outlive the comptime call that registered them.
static const char *const PROCESS_NAMES[] = {
    "__builtin_run_native",
    "__builtin_run_vm",
    "__builtin_spawn",
    "at_quick_exit",
    "atexit",
    "getenv",
    "system",
    "getpid",
    "getppid",
    "getpgrp",
    "setsid",
    "setpgid",
    "getuid",
    "geteuid",
    "getgid",
    "getegid",
    "sleep",
    "usleep",
    "nanosleep",
    "alarm",
    "pause",
    "_exit",
    "execv",
    "execve",
    "execvp",
    "execl",
    "execlp",
    "sysconf",
    "gethostname",
    "setenv",
    "unsetenv",
    "popen",
    "pclose",
    "wait",
    "waitpid",
    "posix_spawn",
    "posix_spawnp",
    "posix_spawnattr_init",
    "posix_spawnattr_destroy",
    "posix_spawnattr_getflags",
    "posix_spawnattr_setflags",
    "posix_spawnattr_getpgroup",
    "posix_spawnattr_setpgroup",
    "posix_spawn_file_actions_init",
    "posix_spawn_file_actions_destroy",
    "posix_spawn_file_actions_addopen",
    "posix_spawn_file_actions_addclose",
    "posix_spawn_file_actions_adddup2",
};

// Host data objects a program can bind (cccc_comptime_is_host_data).
static const char *const SAFE_DATA_NAMES[] = {
    "stdin",
    "stdout",
    "stderr",
    "__stdinp",
    "__stdoutp",
    "__stderrp",
};

static const char *const THREAD_NAMES[] = {
    "__cccc_call_once",
    "__cccc_cleanup_pop",
    "__cccc_cleanup_push",
    "cnd_broadcast",
    "cnd_destroy",
    "cnd_init",
    "cnd_signal",
    "cnd_timedwait",
    "cnd_wait",
    "mtx_destroy",
    "mtx_init",
    "mtx_lock",
    "mtx_timedlock",
    "mtx_trylock",
    "mtx_unlock",
    "pthread_attr_destroy",
    "pthread_attr_getdetachstate",
    "pthread_attr_getguardsize",
    "pthread_attr_getinheritsched",
    "pthread_attr_getschedparam",
    "pthread_attr_getschedpolicy",
    "pthread_attr_getscope",
    "pthread_attr_getstack",
    "pthread_attr_getstacksize",
    "pthread_attr_init",
    "pthread_attr_setdetachstate",
    "pthread_attr_setguardsize",
    "pthread_attr_setinheritsched",
    "pthread_attr_setschedparam",
    "pthread_attr_setschedpolicy",
    "pthread_attr_setscope",
    "pthread_attr_setstack",
    "pthread_attr_setstacksize",
    "pthread_barrier_destroy",
    "pthread_barrier_init",
    "pthread_barrier_wait",
    "pthread_barrierattr_destroy",
    "pthread_barrierattr_getpshared",
    "pthread_barrierattr_init",
    "pthread_barrierattr_setpshared",
    "pthread_cancel",
    "pthread_cond_broadcast",
    "pthread_cond_destroy",
    "pthread_cond_init",
    "pthread_cond_signal",
    "pthread_cond_timedwait",
    "pthread_cond_timedwait_relative_np",
    "pthread_cond_wait",
    "pthread_condattr_destroy",
    "pthread_condattr_getclock",
    "pthread_condattr_getpshared",
    "pthread_condattr_init",
    "pthread_condattr_setclock",
    "pthread_condattr_setpshared",
    "pthread_create",
    "pthread_detach",
    "pthread_equal",
    "pthread_exit",
    "pthread_getname_np",
    "pthread_getschedparam",
    "pthread_getspecific",
    "pthread_join",
    "pthread_key_create",
    "pthread_key_delete",
    "pthread_mutex_destroy",
    "pthread_mutex_init",
    "pthread_mutex_lock",
    "pthread_mutex_timedlock",
    "pthread_mutex_trylock",
    "pthread_mutex_unlock",
    "pthread_mutexattr_destroy",
    "pthread_mutexattr_getprotocol",
    "pthread_mutexattr_getpshared",
    "pthread_mutexattr_gettype",
    "pthread_mutexattr_init",
    "pthread_mutexattr_setprotocol",
    "pthread_mutexattr_setpshared",
    "pthread_mutexattr_settype",
    "pthread_once",
    "pthread_rwlock_destroy",
    "pthread_rwlock_init",
    "pthread_rwlock_rdlock",
    "pthread_rwlock_timedrdlock",
    "pthread_rwlock_timedwrlock",
    "pthread_rwlock_tryrdlock",
    "pthread_rwlock_trywrlock",
    "pthread_rwlock_unlock",
    "pthread_rwlock_wrlock",
    "pthread_rwlockattr_destroy",
    "pthread_rwlockattr_getpshared",
    "pthread_rwlockattr_init",
    "pthread_rwlockattr_setpshared",
    "pthread_self",
    "pthread_setcancelstate",
    "pthread_setcanceltype",
    "pthread_setname_np",
    "pthread_setschedparam",
    "pthread_setspecific",
    "pthread_spin_destroy",
    "pthread_spin_init",
    "pthread_spin_lock",
    "pthread_spin_trylock",
    "pthread_spin_unlock",
    "pthread_testcancel",
    "sched_get_priority_max",
    "sched_get_priority_min",
    "sched_yield",
    "thrd_create",
    "thrd_current",
    "thrd_detach",
    "thrd_equal",
    "thrd_exit",
    "thrd_join",
    "thrd_sleep",
    "thrd_yield",
    "tss_create",
    "tss_delete",
    "tss_get",
    "tss_set",
};

static const char *const SAFE_NAMES[] = {
    "alphasort",
    "globfree",
    "lfind",
    "lsearch",
    "tdelete",
    "tfind",
    "tsearch",
    "twalk",
    "fwprintf",
    "swprintf",
    "vfwprintf",
    "_Exit",
    "abort",
    "abs",
    "aligned_alloc",
    "asctime",
    "atof",
    "atoi",
    "atol",
    "atoll",
    "bsearch",
    "btowc",
    "c16rtomb",
    "c32rtomb",
    "c8rtomb",
    "calloc",
    "clock",
    "ctime",
    "difftime",
    "div",
    "exit",
    "feclearexcept",
    "fegetenv",
    "fegetexceptflag",
    "fegetround",
    "feholdexcept",
    "feraiseexcept",
    "fesetenv",
    "fesetexceptflag",
    "fesetround",
    "fetestexcept",
    "feupdateenv",
    "fflush",
    "fprintf",
    "fputc",
    "fputs",
    "free",
    "free_aligned_sized",
    "free_sized",
    "fwrite",
    "gmtime",
    "gmtime_r",
    "iswalnum",
    "iswalpha",
    "iswblank",
    "iswcntrl",
    "iswctype",
    "iswdigit",
    "iswgraph",
    "iswlower",
    "iswprint",
    "iswpunct",
    "iswspace",
    "iswupper",
    "iswxdigit",
    "imaxabs",
    "imaxdiv",
    "labs",
    "ldiv",
    "llabs",
    "lldiv",
    "localeconv",
    "localtime",
    "localtime_r",
    "malloc",
    "mblen",
    "mbrlen",
    "mbrtoc16",
    "mbrtoc32",
    "mbrtoc8",
    "mbrtowc",
    "mbsinit",
    "mbsrtowcs",
    "mbstowcs",
    "mbtowc",
    "memalignment",
    "memccpy",
    "memchr",
    "memcmp",
    "memcpy",
    "memmove",
    "memset",
    "memset_explicit",
    "mktime",
    "perror",
    "printf",
    "putc",
    "putchar",
    "puts",
    "qsort",
    "quick_exit",
    "rand",
    "realloc",
    "setlocale",
    "snprintf",
    "sprintf",
    "srand",
    "sscanf",
    "strcat",
    "strchr",
    "strcmp",
    "strcoll",
    "strcpy",
    "strcspn",
    "strdup",
    "strerror",
    "strftime",
    "strlen",
    "strncat",
    "strncmp",
    "strncpy",
    "strndup",
    "strpbrk",
    "strrchr",
    "strspn",
    "strstr",
    "strtod",
    "strtof",
    "strtok",
    "strtol",
    "strtold",
    "strtoimax",
    "strtoll",
    "strtoul",
    "strtoull",
    "strtoumax",
    "strxfrm",
    "time",
    "timegm",
    "timespec_get",
    "tolower",
    "toupper",
    "towctrans",
    "towlower",
    "towupper",
    "vfprintf",
    "vprintf",
    "vsnprintf",
    "vsprintf",
    "vsscanf",
    "vswprintf",
    "vwprintf",
    "wcrtomb",
    "wcscat",
    "wcschr",
    "wcscmp",
    "wcscpy",
    "wcslen",
    "wcsncat",
    "wcsncmp",
    "wcsncpy",
    "wcsrchr",
    "wcsrtombs",
    "wcsstr",
    "wcstod",
    "wcstof",
    "wcstoimax",
    "wcstol",
    "wcstold",
    "wcstoll",
    "wcstombs",
    "wcstoul",
    "wcstoull",
    "wcstoumax",
    "wcsxfrm",
    "wctob",
    "wctomb",
    "wctrans",
    "wctype",
    "wmemcpy",
    "wmemmove",
    "wmemset",
    "wprintf",
    "clock_gettime",
    "clock_getres",
    "strnlen",
    "strtok_r",
};

// <ctype.h> predicates and case mappers. Their `_l` locale variants resolve
// through the same entries.
static const char *const CTYPE_NAMES[] = {
    "isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph",
    "islower", "isprint", "ispunct", "isspace", "isupper", "isxdigit",
};

// <math.h> bases. An `f`/`l` suffix resolves through the base entry.
static const char *const MATH_BASES[] = {
    "acos",
    "acosh",
    "acospi",
    "asin",
    "asinh",
    "asinpi",
    "atan",
    "atan2",
    "atan2pi",
    "atanh",
    "atanpi",
    "cabs",
    "cacos",
    "cacosh",
    "carg",
    "casin",
    "casinh",
    "catan",
    "catanh",
    "ccos",
    "ccosh",
    "cexp",
    "cimag",
    "clog",
    "conj",
    "cpow",
    "cproj",
    "creal",
    "csin",
    "csinh",
    "csqrt",
    "ctan",
    "ctanh",
    "canonicalize",
    "cbrt",
    "ceil",
    "copysign",
    "cos",
    "cosh",
    "cospi",
    "erf",
    "erfc",
    "exp",
    "exp10",
    "exp10m1",
    "exp2",
    "exp2m1",
    "expm1",
    "fabs",
    "fdim",
    "floor",
    "fma",
    "fmax",
    "fadd",
    "fdiv",
    "ffma",
    "fmul",
    "fsqrt",
    "fsub",
    "dadd",
    "ddiv",
    "dfma",
    "dmul",
    "dsqrt",
    "dsub",
    "nextdown",
    "nextup",
    "roundeven",
    "compoundn",
    "fmaximum",
    "fmaximum_mag",
    "fmaximum_mag_num",
    "fmaximum_num",
    "fmin",
    "fminimum",
    "fminimum_mag",
    "fminimum_mag_num",
    "fminimum_num",
    "fmod",
    "frexp",
    "fromfp",
    "fromfpx",
    "getpayload",
    "hypot",
    "ilogb",
    "ldexp",
    "lgamma",
    "llogb",
    "llrint",
    "llround",
    "log",
    "log10",
    "log10p1",
    "log1p",
    "log2",
    "log2p1",
    "logb",
    "logp1",
    "lrint",
    "lround",
    "modf",
    "nan",
    "nearbyint",
    "nextafter",
    "nexttoward",
    "pow",
    "pown",
    "powr",
    "remainder",
    "remquo",
    "rint",
    "rootn",
    "round",
    "scalbln",
    "scalbn",
    "setpayload",
    "setpayloadsig",
    "sin",
    "sinh",
    "sinpi",
    "rsqrt",
    "sqrt",
    "tan",
    "tanh",
    "tanpi",
    "tgamma",
    "totalorder",
    "totalordermag",
    "trunc",
    "ufromfp",
    "ufromfpx",
};

// Internal helpers the compiler emits calls to, and the comptime builtins.
static const char *const SAFE_PREFIXES[] = {
    "__builtin_",
    "__cccc_",
    "__sincos",
    "cccc_",
};

static const struct {
    const char *const *names;
    size_t             count;
    ComptimeClass      cls;
} TABLES[] = {
#define T(arr, c) {arr, sizeof(arr) / sizeof(arr[0]), c}
    T(FS_NAMES, CT_FS),          T(PROCESS_NAMES, CT_PROCESS),
    T(THREAD_NAMES, CT_THREAD),  T(SAFE_NAMES, CT_SAFE),
    T(CTYPE_NAMES, CT_SAFE),     T(DLOPEN_NAMES, CT_DLOPEN),
    T(SAFE_DATA_NAMES, CT_SAFE),
#undef T
};

static const char *const CLASS_NAMES[CT_CLASS_COUNT] = {
    "safe", "fs", "process", "dlopen", "thread",
};

static HashMap        by_name;
static HashMap        math_bases;
static pthread_once_t table_once = PTHREAD_ONCE_INIT;

static void build_tables(void) {
    for (size_t t = 0; t < sizeof(TABLES) / sizeof(TABLES[0]); t++)
        for (size_t i = 0; i < TABLES[t].count; i++)
            hashmap_put(&by_name, TABLES[t].names[i],
                        (void *)(uintptr_t)(TABLES[t].cls + 1));
    for (size_t i = 0; i < sizeof(MATH_BASES) / sizeof(MATH_BASES[0]); i++)
        hashmap_put(&math_bases, MATH_BASES[i], (void *)(uintptr_t)1);
}

static int lookup_exact(const char *name, size_t len) {
    void *v = hashmap_get2(&by_name, name, (int)len);
    return v ? (int)(uintptr_t)v - 1 : -1;
}

// The macOS SDK's half-precision spelling: `__sqrtf16` is `sqrt`.
static bool is_half_math_name(const char *name, size_t len) {
    return len > 5 && name[0] == '_' && name[1] == '_' &&
           memcmp(name + len - 3, "f16", 3) == 0 &&
           hashmap_get2(&math_bases, name + 2, (int)len - 5);
}

int cccc_comptime_class_of(const char *name) {
    if (!name)
        return -1;
    pthread_once(&table_once, build_tables);

    size_t len = strlen(name);
    int    cls = lookup_exact(name, len);
    if (cls >= 0)
        return cls;

    // `f`/`l` math variants share their base's class.
    if (len > 1 && (name[len - 1] == 'f' || name[len - 1] == 'l') &&
        hashmap_get2(&math_bases, name, (int)len - 1))
        return CT_SAFE;
    if (hashmap_get2(&math_bases, name, (int)len) ||
        is_half_math_name(name, len))
        return CT_SAFE;

    // -fasm-passthru thunks run arbitrary host assembly.
    if (strncmp(name, "__cccc_asm_passthru_", 20) == 0)
        return -1;

    for (size_t i = 0; i < sizeof(SAFE_PREFIXES) / sizeof(SAFE_PREFIXES[0]);
         i++)
        if (strncmp(name, SAFE_PREFIXES[i], strlen(SAFE_PREFIXES[i])) == 0)
            return CT_SAFE;
    return -1;
}

bool cccc_comptime_is_math_name(const char *name, size_t len) {
    pthread_once(&table_once, build_tables);
    if (hashmap_get2(&math_bases, name, (int)len) ||
        is_half_math_name(name, len))
        return true;
    return len > 1 && (name[len - 1] == 'f' || name[len - 1] == 'l') &&
           hashmap_get2(&math_bases, name, (int)len - 1);
}

const char *cccc_comptime_class_name(ComptimeClass cls) {
    return (unsigned)cls < CT_CLASS_COUNT ? CLASS_NAMES[cls] : "?";
}

bool cccc_comptime_parse_classes(const char *list, unsigned *mask, char *bad,
                                 int bad_size) {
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
        size_t len = (size_t)(end - start);
        if (len == 0)
            continue;

        if (len == 3 && strncmp(start, "all", 3) == 0) {
            *mask = COMPTIME_ALLOW_ALL;
            continue;
        }
        bool found = false;
        // "safe" is not grantable: it is always on.
        for (int c = CT_SAFE + 1; c < CT_CLASS_COUNT; c++) {
            if (strlen(CLASS_NAMES[c]) == len &&
                strncmp(start, CLASS_NAMES[c], len) == 0) {
                *mask |= 1u << c;
                found  = true;
                break;
            }
        }
        if (!found) {
            snprintf(bad, (size_t)bad_size, "%.*s", (int)len, start);
            return false;
        }
    }
    return true;
}

static bool class_allowed(unsigned mask, int cls) {
    if (cls == CT_SAFE)
        return true;
    if (cls < 0)
        return (mask & COMPTIME_ALLOW_UNCLASSIFIED) != 0;
    return (mask & (1u << cls)) != 0;
}

bool cccc_comptime_name_allowed(unsigned mask, const char *name, int *cls_out) {
    int cls = cccc_comptime_class_of(name);
    if (cls_out)
        *cls_out = cls;
    return class_allowed(mask, cls);
}

void cccc_comptime_enforce(VirtualMachine *vm, const void *func_ptr,
                           const char *name) {
    if (vm->comptime_depth == 0)
        return;
    const CcBuiltin *b = func_ptr ? cccc_builtin_find(func_ptr) : NULL;
    int cls = b && !strcmp(name, b->name) ? b->cls
                                          : cccc_comptime_class_of(name);
    if (class_allowed(cc_tooling(vm)->comptime_allow, cls))
        return;
    if (vm->embedded)
        error("comptime call to '%s' denied (%s%s); the host can allow it "
              "with cc_comptime_allow(vm, \"%s\")",
              name ? name : "<anonymous>",
              cls < 0 ? "not in any capability " : "",
              cls < 0 ? "class" : cccc_comptime_class_name(cls),
              cls < 0 ? "all" : cccc_comptime_class_name(cls));
    if (cls < 0)
        error("error: comptime call to '%s' denied (not in any capability "
              "class); "
              "pass --comptime-allow=all",
              name ? name : "<anonymous>");
    error("error: comptime call to '%s' denied (class %s); pass "
          "--comptime-allow=%s",
          name ? name : "<anonymous>", cccc_comptime_class_name(cls),
          cccc_comptime_class_name(cls));
}
