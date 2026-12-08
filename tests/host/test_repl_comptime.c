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

// Host-side test for comptime functions and variables in a REPL session.

#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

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

static VirtualMachine vm;

static long long eval(const char *expr) {
    long long v  = -999999;
    int       rc = cc_repl_eval(&vm, expr, &v);
    CHECK(rc == 0, "eval failed: %s", expr);
    return v;
}

static void run(const char *src) {
    CHECK(cc_repl_eval(&vm, src, NULL) == 0, "unit failed: %s", src);
}

static void refused(const char *src) {
    CHECK(cc_repl_eval(&vm, src, NULL) != 0, "unit accepted: %s", src);
}

static void test_calls(void) {
    run("[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(41); }");
    CHECK(eval("ct() + 1") == 42, "a call in an expression");
    CHECK(eval("int v; v = 1; v + ct()") == 42, "a call after declarations");
    CHECK(eval("ct();") == 41, "a non-void call stays an expression");
    run("int g = ct();");
    CHECK(eval("g") == 41, "a call in a global initializer");
    run("int old(void) { return ct(); }");
    run("[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(7); }");
    CHECK(eval("ct()") == 7, "a redefinition");
    run("[[cccc::comptime]] Node *half(void) {"
        " return MakeFloatLiteral(2.5); }");
    CHECK(eval("(half() + 1) * 2 == 7") == 1, "arithmetic on a call");
    CHECK(eval("old()") == 41, "compiled code keeps its expansion");
}

static void test_session_types(void) {
    run("struct P { int a, b, c; };");
    run("[[cccc::comptime]] Node *members(void) {"
        " return MakeIntLiteral(StructMemberCount(GetType(\"P\"))); }");
    CHECK(eval("members()") == 3, "a struct typed earlier");
}

static void test_variables(void) {
    run("[[cccc::comptime]] int knob = 5;");
    run("[[cccc::comptime]] Node *read_knob(void) {"
        " return MakeIntLiteral(knob); }");
    CHECK(eval("read_knob()") == 5, "a variable declared first");
    run("[[cccc::comptime]] int knob = 9;");
    CHECK(eval("read_knob()") == 9, "a redefined variable");
}

static void test_generators(void) {
    run("[[cccc::comptime]] void make(void) {"
        " Obj *fn = MakeFunction(\"made\", GetType(\"int\"));"
        " FnSetBody(fn, MakeReturn(MakeIntLiteral(12))); }");
    run("make();");
    CHECK(eval("made()") == 12, "a file-scope call");
}

static void test_refused(void) {
    refused("[[cccc::comptime]] Node *broken(void) { return nope; }");
    refused("broken()");
    CHECK(eval("ct()") == 7, "the earlier program still expands");
    refused("#if 1\n[[cccc::comptime]] Node *ct(void) {"
            " return MakeIntLiteral(1); }\nint bad = nope;\n#endif");
    CHECK(eval("ct()") == 7, "a refused redefinition");
    refused("int sized[ct()];");
    CHECK(eval("ct()") == 7, "after a call the session cannot run");
}

// A loaded file keeps the file rules: `build();` runs although it is not void.
static void test_loaded_generator(void) {
    char  path[] = "/tmp/cccc-repl-gen-XXXXXX";
    FILE *f      = fdopen(mkstemp(path), "w");
    fputs("[[cccc::comptime]] Node *build(void) {\n"
          "    Obj *fn = MakeFunction(\"built\", GetType(\"int\"));\n"
          "    FnSetBody(fn, MakeReturn(MakeIntLiteral(5)));\n"
          "    return NULL;\n"
          "}\n"
          "build();\n",
          f);
    fclose(f);
    CHECK(cc_repl_load_file(&vm, path) == 0, "load");
    unlink(path);
    CHECK(eval("built()") == 5, "a generator in a loaded file");
}

static void write_file(const char *path, int value) {
    FILE *f = fopen(path, "w");
    fprintf(f,
            "[[cccc::comptime]] Node *from_file(void) {"
            " return MakeIntLiteral(%d); }\n"
            "int read_file(void) { return from_file(); }\n",
            value);
    fclose(f);
}

static void test_loaded_file(void) {
    char path[] = "/tmp/cccc-repl-ct-XXXXXX";
    close(mkstemp(path));
    write_file(path, 20);
    CHECK(cc_repl_load_file(&vm, path) == 0, "load");
    CHECK(eval("read_file()") == 20, "a loaded comptime function");
    write_file(path, 22);
    CHECK(cc_debug_reload(&vm, path) == 0, "reload");
    CHECK(eval("read_file()") == 22, "a reloaded comptime function");
    unlink(path);
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm);
    cc_load_stdlib(&vm);
    cc_repl_init(&vm);

    test_calls();
    test_session_types();
    test_variables();
    test_generators();
    test_refused();
    test_loaded_generator();
    test_loaded_file();

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl comptime\n");
    return failed;
}
