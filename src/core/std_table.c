// std_table.c -- CCCC's bundled headers, embedded into the binary.
//
// One row per header: the name it is included by, the file it comes from, and
// the name of its stdlib registration function (0 for none). A new file under
// include/ needs a row here or it is only found when run from the repository
// root.
//
// Rows are sorted by name: get_std_header() binary-searches them. A tool
// registers its headers by their public `cccc/...` name
// (cc_register_private_header); they resolve from disk first, then here.

#include "./embed.h"
#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include <stdlib.h>
#include <string.h>

#define STD_HEADERS(X)                                                         \
    X(std_assert_h, "assert.h", "include/assert.h", 0)                         \
    X(std_complex_h, "complex.h", "include/complex.h",                         \
      "register_complex_functions")                                            \
    X(std_ctype_h, "ctype.h", "include/ctype.h", "register_ctype_functions")   \
    X(std_dirent_h, "dirent.h", "include/dirent.h", 0)                         \
    X(std_dlfcn_h, "dlfcn.h", "include/dlfcn.h", 0)                            \
    X(std_errno_h, "errno.h", "include/errno.h", "register_errno_functions")   \
    X(std_fcntl_h, "fcntl.h", "include/fcntl.h", 0)                            \
    X(std_fenv_h, "fenv.h", "include/fenv.h", "register_fenv_functions")       \
    X(std_float_h, "float.h", "include/float.h", 0)                            \
    X(std_ftw_h, "ftw.h", "include/ftw.h", 0)                                  \
    X(std_glob_h, "glob.h", "include/glob.h", 0)                               \
    X(std_inttypes_h, "inttypes.h", "include/inttypes.h", 0)                   \
    X(std_iso646_h, "iso646.h", "include/iso646.h", 0)                         \
    X(std_limits_h, "limits.h", "include/limits.h", 0)                         \
    X(std_locale_h, "locale.h", "include/locale.h",                            \
      "register_locale_functions")                                             \
    X(std_math_h, "math.h", "include/math.h", "register_math_functions")       \
    X(std_pthread_h, "pthread.h", "include/pthread.h",                         \
      "register_threads_functions")                                            \
    X(std_sched_h, "sched.h", "include/sched.h", "register_threads_functions") \
    X(std_search_h, "search.h", "include/search.h", 0)                         \
    X(std_setjmp_h, "setjmp.h", "include/setjmp.h", 0)                         \
    X(std_signal_h, "signal.h", "include/signal.h",                            \
      "register_signal_functions")                                             \
    X(std_spawn_h, "spawn.h", "include/spawn.h", 0)                            \
    X(std_stdalign_h, "stdalign.h", "include/stdalign.h", 0)                   \
    X(std_stdarg_h, "stdarg.h", "include/stdarg.h", 0)                         \
    X(std_stdatomic_h, "stdatomic.h", "include/stdatomic.h", 0)                \
    X(std_stdbit_h, "stdbit.h", "include/stdbit.h", 0)                         \
    X(std_stdbool_h, "stdbool.h", "include/stdbool.h", 0)                      \
    X(std_stdckdint_h, "stdckdint.h", "include/stdckdint.h", 0)                \
    X(std_stddef_h, "stddef.h", "include/stddef.h", 0)                         \
    X(std_stdint_h, "stdint.h", "include/stdint.h", 0)                         \
    X(std_stdio_h, "stdio.h", "include/stdio.h", "register_stdio_functions")   \
    X(std_stdlib_h, "stdlib.h", "include/stdlib.h",                            \
      "register_stdlib_functions")                                             \
    X(std_stdnoreturn_h, "stdnoreturn.h", "include/stdnoreturn.h", 0)          \
    X(std_string_h, "string.h", "include/string.h",                            \
      "register_string_functions")                                             \
    X(std_sys_stat_h, "sys/stat.h", "include/sys/stat.h", 0)                   \
    X(std_sys_types_h, "sys/types.h", "include/sys/types.h", 0)                \
    X(std_sys_wait_h, "sys/wait.h", "include/sys/wait.h", 0)                   \
    X(std_tgmath_h, "tgmath.h", "include/tgmath.h", 0)                         \
    X(std_threads_h, "threads.h", "include/threads.h",                         \
      "register_threads_functions")                                            \
    X(std_time_h, "time.h", "include/time.h", "register_time_functions")       \
    X(std_uchar_h, "uchar.h", "include/uchar.h", "register_wide_functions")    \
    X(std_unistd_h, "unistd.h", "include/unistd.h", 0)                         \
    X(std_wchar_h, "wchar.h", "include/wchar.h", "register_wide_functions")    \
    X(std_wctype_h, "wctype.h", "include/wctype.h", "register_wide_functions")

#define X(id, name, path, reg) EMBED_DECL(id, path);
STD_HEADERS(X)
#undef X

typedef struct {
    const char *name;
    const char *src;
    const char *reg_fn;
} StdHeader;

static const StdHeader std_headers[] = {
#define X(id, name, path, reg) {name, id, reg},
    STD_HEADERS(X)
#undef X
};

#define STD_HEADER_COUNT (int)(sizeof(std_headers) / sizeof(std_headers[0]))

static int std_header_cmp(const void *key, const void *elem) {
    return strcmp((const char *)key, ((const StdHeader *)elem)->name);
}

static const StdHeader *find_std_header(const char *name) {
    return bsearch(name, std_headers, STD_HEADER_COUNT, sizeof(StdHeader),
                   std_header_cmp);
}

#define MAX_PRIVATE_HEADERS 48
#define MAX_PRIVATE_TAGS    8

static struct {
    const char *name, *src;
    bool library;
} private_headers[MAX_PRIVATE_HEADERS];
static int private_header_count;

static struct {
    const char *tag;
    bool        own_header;
} private_tags[MAX_PRIVATE_TAGS];
static int private_tag_count;

static void add_private_header(const char *name, const char *src,
                               bool library) {
    if (private_header_count >= MAX_PRIVATE_HEADERS)
        error("too many private headers (raise MAX_PRIVATE_HEADERS)");
    private_headers[private_header_count++] =
        (typeof(private_headers[0])){name, src, library};
}

void cc_register_private_header(const char *name, const char *src) {
    add_private_header(name, src, false);
}

void cc_register_library_header(const char *name, const char *src) {
    add_private_header(name, src, true);
}

void cc_register_private_tag(const char *tag, bool own_header) {
    if (private_tag_count < MAX_PRIVATE_TAGS)
        private_tags[private_tag_count++] =
            (typeof(private_tags[0])){tag, own_header};
}

const char *get_private_header(const char *name) {
    for (int i = 0; i < private_header_count; i++)
        if (!strcmp(private_headers[i].name, name))
            return private_headers[i].src;
    return 0;
}

const char *get_private_header_name(int i) {
    return i >= 0 && i < private_header_count ? private_headers[i].name : 0;
}

// The registered name a path or key ends in ("cccc/reflection.h" under any
// directory or the "<embedded>/" prefix), or NULL.
static const char *cccc_header_name(const char *name) {
    for (const char *p = name; p && *p; p++)
        if ((p == name || p[-1] == '/') && !strncmp(p, "cccc/", 5) &&
            get_private_header(p))
            return p;
    return NULL;
}

// True for a path or key naming one of cccc's own registered headers
// ("cccc/reflection.h" under any directory or the "<embedded>/" prefix).
bool cc_name_is_cccc_header(const char *name) {
    return cccc_header_name(name) != NULL;
}

bool cc_name_is_library_header(const char *name) {
    const char *own = cccc_header_name(name);
    for (int i = 0; own && i < private_header_count; i++)
        if (!strcmp(private_headers[i].name, own))
            return private_headers[i].library;
    return false;
}

bool cc_private_tag(const char *tag, bool *own_header) {
    for (int i = 0; i < private_tag_count; i++)
        if (!strcmp(private_tags[i].tag, tag)) {
            if (own_header)
                *own_header = private_tags[i].own_header;
            return true;
        }
    return false;
}

const char *get_std_header(const char *filename) {
    const StdHeader *h = find_std_header(filename);
    return h ? h->src : get_private_header(filename);
}

const char *get_stdlib_reg_fn_name(const char *header) {
    const StdHeader *h = find_std_header(header);
    return h ? h->reg_fn : 0;
}

const char *get_std_header_name(int i) {
    if (i >= STD_HEADER_COUNT)
        return get_private_header_name(i - STD_HEADER_COUNT);
    return i >= 0 ? std_headers[i].name : 0;
}
