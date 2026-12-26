/*
 CCCC: Comprehensiev C Compensation Compiler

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

// Host-side check of the comptime capability classes: every natively
// registered function must be listed in src/cccc/comptime_policy.c, and the class
// parsing/grant logic must behave.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "comptime_policy.h"
#include "tooling.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)


// Every function a bundled POSIX header declares needs a capability class, so
// a new declaration fails closed rather than being denied only by accident.
static void check_header_functions(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        CHECK(0, "cannot read %s (run from the repository root)", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *text = calloc((size_t)n + 1, 1);
    if (fread(text, 1, (size_t)n, f) != (size_t)n)
        CHECK(0, "short read of %s", path);
    fclose(f);

    for (char *p = strstr(text, "extern "); p; p = strstr(p + 1, "\nextern ")) {
        if (*p == '\n')
            p++;
        char *end   = strchr(p, ';');
        char *paren = strchr(p, '(');
        if (!end || !paren || paren > end)
            continue;
        char *name_end = paren;
        while (name_end > p && isspace((unsigned char)name_end[-1]))
            name_end--;
        char *name = name_end;
        while (name > p && (isalnum((unsigned char)name[-1]) || name[-1] == '_'))
            name--;
        char buf[128];
        snprintf(buf, sizeof buf, "%.*s", (int)(name_end - name), name);
        CHECK(buf[0] && cccc_comptime_class_of(buf) >= 0,
              "'%s' is declared in %s but has no comptime capability class "
              "(add it to src/cccc/comptime_policy.c)",
              buf, path);
    }
    free(text);
}

// A builtin's stored properties are what looking its name up gives, so caching
// them admits nothing the lookup would refuse.
static void check_builtins(void) {
    int count = 0;
    for (const CcBuiltin *b = cc_builtins; b; b = b->next, count++) {
        const CcBuiltin *found = cccc_builtin_find(b->fn);
        CHECK(found && found->fn == b->fn, "%s not found", b->name);
        if (!found || found != b)
            continue;
        const char *spec = cccc_comptime_arg_spec(b->name);
        CHECK(b->cls == cccc_comptime_class_of(b->name), "%s class", b->name);
        CHECK(b->spec_row ? spec && !strcmp(spec, b->spec_row)
                          : !spec || !*spec,
              "%s spec row", b->name);
        CHECK(strcmp(b->name, "__builtin_quote") || b->precheck,
              "%s lost its precheck", b->name);
        CHECK(b->converts_result || !spec || !strchr(spec, '>'),
              "%s skips its result conversion", b->name);
    }
    CHECK(count > 100, "only %d builtins linked", count);
}

int main(void) {
    VirtualMachine vm;
    cc_init(&vm, 0);
    cc_load_stdlib(&vm);

    for (int i = 0; i < vm.compiler.ffi_count; i++) {
        const char *name = vm.compiler.ffi_table[i].name;
        CHECK(cccc_comptime_class_of(name) >= 0,
              "'%s' is registered but has no comptime capability class "
              "(add it to src/cccc/comptime_policy.c)",
              name);
    }

    for (int i = 0; i < vm.compiler.ffi_count; i++) {
        const char *name = vm.compiler.ffi_table[i].name;
        if (cccc_comptime_class_of(name) == CT_SAFE)
            CHECK(cccc_comptime_arg_spec(name) != NULL,
                  "safe '%s' has no pointer-argument spec "
                  "(add it to src/cccc/comptime_args.c)",
                  name);
    }
    for (int i = 0; i < vm.compiler.cdata_count; i++) {
        const char *name = vm.compiler.cdata_table[i].name;
        CHECK(cccc_comptime_class_of(name) >= 0,
              "host data '%s' has no comptime capability class "
              "(add it to src/cccc/comptime_policy.c)",
              name);
        CHECK(cccc_comptime_is_host_data(name),
              "host data '%s' has no comptime view "
              "(add it to HOST_DATA in src/cccc/comptime_args.c)",
              name);
    }
    CHECK(cccc_comptime_class_of("stdout") >= 0, "stdout unclassified");

    static const char *const POSIX_HEADERS[] = {
        "include/unistd.h",   "include/fcntl.h",   "include/dirent.h",
        "include/spawn.h",    "include/sys/stat.h", "include/sys/wait.h",
        "include/ftw.h",      "include/glob.h",     "include/search.h",
        "include/pthread.h",  "include/sched.h",
    };
    for (size_t i = 0; i < sizeof POSIX_HEADERS / sizeof *POSIX_HEADERS; i++)
        check_header_functions(POSIX_HEADERS[i]);

    check_builtins();

    CHECK(cccc_comptime_arg_spec("fopen") == NULL, "fopen is not spec'd");
    CHECK(strcmp(cccc_comptime_arg_spec("sqrtf"), "") == 0, "sqrtf spec");
    CHECK(strcmp(cccc_comptime_arg_spec("modff"), "- w=4") == 0, "modff spec");
    CHECK(strcmp(cccc_comptime_arg_spec("isalpha"), "") == 0, "isalpha");

    CHECK(cccc_comptime_class_of("strlen") == CT_SAFE, "strlen not safe");
    CHECK(cccc_comptime_class_of("sqrtf") == CT_SAFE, "sqrtf not safe");
    CHECK(cccc_comptime_class_of("isalpha") == CT_SAFE, "isalpha");
    CHECK(cccc_comptime_class_of("__builtin_gensym") == CT_SAFE, "builtin");
    CHECK(cccc_comptime_class_of("fopen") == CT_FS, "fopen not fs");
    CHECK(cccc_comptime_class_of("system") == CT_PROCESS, "system not process");
    CHECK(cccc_comptime_class_of("getenv") == CT_PROCESS, "getenv not process");
    CHECK(cccc_comptime_class_of("thrd_create") == CT_THREAD, "thrd_create");
    CHECK(cccc_comptime_class_of("atexit") == CT_PROCESS, "atexit not process");
    CHECK(cccc_comptime_class_of("dlopen") == CT_DLOPEN, "dlopen");
    CHECK(cccc_comptime_class_of("no_such_function") == -1, "unknown name");

    unsigned mask = 0;
    char     bad[32];
    CHECK(cccc_comptime_parse_classes("fs, process", &mask, bad, sizeof(bad)),
          "parse fs,process");
    CHECK(mask == ((1u << CT_FS) | (1u << CT_PROCESS)), "mask = %x", mask);
    CHECK(!cccc_comptime_parse_classes("fs,bogus", &mask, bad, sizeof(bad)) &&
              strcmp(bad, "bogus") == 0,
          "bogus class accepted");
    CHECK(!cccc_comptime_parse_classes("safe", &mask, bad, sizeof(bad)),
          "'safe' is not grantable");

    CHECK(cccc_comptime_name_allowed(0, "strlen", NULL), "safe denied");
    CHECK(!cccc_comptime_name_allowed(0, "fopen", NULL), "fopen allowed");
    CHECK(cccc_comptime_name_allowed(1u << CT_FS, "fopen", NULL), "fs grant");
    CHECK(!cccc_comptime_name_allowed(1u << CT_FS, "system", NULL),
          "fs grants process");
    CHECK(!cccc_comptime_name_allowed(1u << CT_FS, "no_such_function", NULL),
          "unclassified allowed without all");
    mask = 0;
    cccc_comptime_parse_classes("all", &mask, bad, sizeof(bad));
    CHECK(cccc_comptime_name_allowed(mask, "no_such_function", NULL),
          "all does not admit unclassified");

    cc_destroy(&vm);
    if (failed)
        return 1;
    printf("PASS: comptime policy\n");
    return 0;
}
