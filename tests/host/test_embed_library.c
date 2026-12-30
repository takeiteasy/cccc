// Shared libraries and late include directories, through the public header.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cccc.h"

static int             failures;
static VirtualMachine *vm;
static char            dir[] = "/tmp/cccc-library.XXXXXX";

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

#ifdef __APPLE__
#define EXT "dylib"
#else
#define EXT "so"
#endif

static const char *in_dir(const char *file) {
    static char path[200];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    return path;
}

static void write_file(const char *file, const char *text) {
    FILE *f = fopen(in_dir(file), "w");
    if (!f || fputs(text, f) < 0 || fclose(f))
        exit(2);
}

static void build(const char *source, const char *out) {
    char        cmd[600];
    const char *cc = getenv("CC");
    snprintf(cmd, sizeof cmd, "%s -shared -fPIC -o %s/%s %s/%s",
             cc ? cc : "cc", dir, out, dir, source);
    if (system(cmd) != 0)
        exit(2);
}

static int add(const char *source) {
    return cc_compile_string(vm, "unit.c", source);
}

static bool refused(const char *source, const char *message) {
    CcDiagnostic d;
    if (add(source) == 0)
        return false;
    for (int i = 0; cc_get_diagnostic(vm, i, &d); i++)
        if (!d.severity && strstr(d.message, message))
            return true;
    return false;
}

static long long call(const char *name) {
    long long ret = -999;
    return cc_call(vm, name, NULL, &ret, NULL) == 0 ? ret : -999;
}

static void start(void) {
    vm = cc_new(0);
    cc_library_dir(vm, dir);
}

int main(void) {
    if (!mkdtemp(dir))
        return 2;
    write_file("shapes.c",
               "struct pair { int x, y; };\n"
               "int shapes_count = 7;\n"
               "int shapes_add(int a, int b) { return a + b; }\n"
               "float shapes_half(float x) { return x / 2; }\n"
               "struct pair shapes_pair(int x, int y) {\n"
               "    return (struct pair){x, y};\n"
               "}\n"
               "int shapes_apply(int (*f)(int), int n) { return f(n) + 1; }\n"
               "int shapes_sum(int n, ...) {\n"
               "    __builtin_va_list ap; __builtin_va_start(ap, n);\n"
               "    int s = 0; while (n--) s += __builtin_va_arg(ap, int);\n"
               "    __builtin_va_end(ap); return s;\n"
               "}\n");
    build("shapes.c", "libshapes." EXT);
    write_file("other.c", "int other_one(void) { return 1; }\n");
    build("other.c", "libother." EXT);
    write_file("shapes.h", "#include <stdio.h>\n#include <stdint.h>\n"
                           "struct pair { int x, y; };\n"
                           "extern int shapes_count;\n"
                           "int shapes_add(int, int);\n"
                           "float shapes_half(float);\n"
                           "struct pair shapes_pair(int, int);\n"
                           "int shapes_apply(int (*)(int), int);\n"
                           "int shapes_sum(int, ...);\n"
                           "int shapes_missing(int);\n");
    write_file("stdio.h", "#error the late directory's stdio.h\n");

    // In the first unit, and then in later ones.
    start();
    cc_include_after(vm, dir);
    CHECK(cc_link_library(vm, "nosuch") == -1);
    CHECK(cc_link_library(vm, "shapes") == 0);
    CHECK(cc_link_library(vm, "shapes") == 0);
    CHECK(add("#include <shapes.h>\n"
              "int first(void) { return shapes_add(40, 2); }\n") == 0);
    CHECK(call("first") == 42);
    CHECK(add("static int twice(int n) { return n * 2; }\n"
              "int rest(void) {\n"
              "    struct pair p = shapes_pair(3, 4);\n"
              "    int (*f)(int, int) = shapes_add;\n"
              "    char b[8]; snprintf(b, sizeof b, \"%d\", p.x);\n"
              "    return shapes_half(5.0f) == 2.5f && p.x == 3 && p.y == 4 &&\n"
              "           shapes_apply(twice, 5) == 11 && f(1, 2) == 3 &&\n"
              "           shapes_sum(3, 1, 2, 3) == 6 && shapes_count == 7 &&\n"
              "           b[0] == '3';\n"
              "}\n") == 0);
    CHECK(call("rest") == 1);
    CHECK(refused("int bad(void) { return shapes_missing(1); }",
                  "undefined function: shapes_missing"));
    // The program's own definition wins, also over a bound name.
    CHECK(add("int shapes_missing(int n) { return n; }\n"
              "int own(void) { return shapes_missing(5); }") == 0);
    CHECK(call("own") == 5);
    CHECK(add("int shapes_add(int a, int b) { return a * b; }\n"
              "int over(void) { return shapes_add(5, 5); }") == 0);
    CHECK(call("over") == 25);
    // A library that comes after its prototype.
    CHECK(add("int other_one(void);") == 0);
    CHECK(refused("int o(void) { return other_one(); }", "undefined function"));
    CHECK(cc_link_library(vm, in_dir("libother." EXT)) == 0);
    CHECK(add("int o(void) { return other_one(); }") == 0);
    CHECK(call("o") == 1);
    cc_free(vm);

    // The pragma, in a first and in a later unit.
    start();
    CHECK(add("#pragma cccc link(\"other\")\n"
              "int other_one(void); int o(void) { return other_one(); }") == 0);
    CHECK(call("o") == 1);
    CHECK(refused("#pragma cccc link(\"nosuch\")\nint n;",
                  "cannot load library 'nosuch'"));
    CHECK(refused("#pragma cccc link(\"nosuch\")", "cannot load library"));
    CHECK(refused("#pragma cccc link(\"shapes\")\nint n = ;", "expression"));
    CHECK(refused("int s(void) { extern int shapes_add(int, int);\n"
                  "return shapes_add(1, 2); }",
                  "undefined function"));
    CHECK(add("#pragma cccc link(\"shapes\")\n"
              "int shapes_add(int, int);\n"
              "int s(void) { return shapes_add(1, 2); }") == 0);
    CHECK(call("s") == 3);
    cc_free(vm);

#ifndef __APPLE__
    // Only the versioned file, as without the development package.
    build("other.c", "libversioned.so.3");
    start();
    CHECK(cc_link_library(vm, "versioned") == 0);
    cc_free(vm);
#endif

    // A unit that fails after its library is linked leaves nothing behind.
    start();
    CHECK(add("int n;") == 0);
    CHECK(refused("#pragma cccc link(\"shapes\")\n"
                  "int shapes_half(int); int nowhere(void);\n"
                  "int f(void) { return shapes_half(1) + nowhere(); }",
                  "undefined"));
    CHECK(refused("float shapes_half(float);\n"
                  "int f(void) { return shapes_half(5) == 2.5f; }",
                  "undefined function"));
    CHECK(add("#pragma cccc link(\"shapes\")\n"
              "float shapes_half(float);\n"
              "int f(void) { return shapes_half(5) == 2.5f; }") == 0);
    CHECK(call("f") == 1);
    CHECK(add("int other_one(void); void missing(void);") == 0);
    CHECK(cc_link_library(vm, "other") == 0);
    CHECK(refused("void g(void) { missing(); }", "undefined function"));
    CHECK(add("int o(void) { return other_one(); }") == 0);
    CHECK(call("o") == 1);
    // Not libc's exit, which the library depends on and would end the host.
    if (cc_enable_comptime())
        CHECK(add("void exit(int); void e(void) { exit(3); }") == 0 &&
              cc_call(vm, "e", NULL, NULL, NULL) == CC_CALL_EXITED);
    else
        CHECK(refused("void exit(int); void e(void) { exit(3); }",
                      "undefined function"));
    // The library's data in an initializer, which runs once.
    CHECK(add("extern int shapes_count; int *count = &shapes_count;\n"
              "int read(void) { int n = *count; count = &n; return n; }\n"
              "void clear(void) { static int none; count = &none; }") == 0);
    CHECK(call("read") == 7);
    CHECK(call("clear") != -999 && add("int m;") == 0 && call("read") == 0);
    cc_free(vm);

    // The same with a header that lets the program use libc.
    start();
    CHECK(add("#include <unistd.h>\n#include <stdlib.h>\n"
              "void e(void) { exit(3); } void a(void) { abort(); }") == 0);
    long long status = 0;
    CHECK(cc_call(vm, "e", NULL, &status, NULL) == CC_CALL_EXITED &&
          status == 3);
    CHECK(cc_call(vm, "a", NULL, &status, NULL) == CC_CALL_EXITED &&
          status == 134);
    cc_free(vm);
    for (int late = 0; late < 2; late++) {
        start();
        if (late)
            CHECK(add("int n;") == 0);
        CHECK(add("#include <unistd.h>\nvoid exit(int); void abort(void);\n"
                  "void e(void) { exit(3); } void u(void) { _exit(4); }\n"
                  "void a(void) { abort(); }") == 0);
        CHECK(cc_call(vm, "e", NULL, &status, NULL) == CC_CALL_EXITED &&
              status == 3);
        CHECK(cc_call(vm, "u", NULL, &status, NULL) == CC_CALL_EXITED &&
              status == 4);
        CHECK(cc_call(vm, "a", NULL, &status, NULL) == CC_CALL_EXITED &&
              status == 134);
        cc_free(vm);
    }

    // libc's functions in the first unit.
    start();
    CHECK(add("#include <unistd.h>\nint id(void) { return getpid(); }") == 0);
    CHECK(call("id") == getpid());
    cc_free(vm);

    char cmd[100];
    snprintf(cmd, sizeof cmd, "rm -r %s", dir);
    CHECK(system(cmd) == 0);
    if (failures)
        return 1;
    printf("PASS: libraries for a host's program\n");
    return 0;
}
