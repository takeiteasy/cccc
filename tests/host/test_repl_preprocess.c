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

// Host-side test for directives and macros in REPL units.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "tooling.h"
#include "tooling.h"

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

static void test_directives(void) {
    run("#include <stdlib.h>");
    CHECK(eval("abs(-3)") == 3, "a function from an included header");
    run("#define SQ(x) \\\n ((x) * (x))");
    CHECK(eval("SQ(4)") == 16, "a macro lasts");
    run("#undef SQ");
    refused("SQ(4)");
}

static void test_refused_unit(void) {
    refused("#include <stdint.h>\n#define LOST 1\nint bad = nope;");
    refused("LOST");
    refused("int32_t early;");
    run("#include <stdint.h>");
    run("int32_t late = 2;");
    refused("#if 1\nint open_block;");
    run("#define AFTER 5");
    CHECK(eval("AFTER") == 5, "an unclosed #if does not stay open");
}

static void test_comptime_unit(void) {
    run("#pragma cccc comptime include <cccc/reflection.h>");
    run("[[cccc::comptime]] Node *ct(void) { return MakeIntLiteral(41); }");
    CHECK(eval("ct() + 1") == 42, "a comptime call");
}

// The line reader, which only :load and the prompt use.
static void test_loaded_file(void) {
    char  path[] = "/tmp/cccc-repl-pp-XXXXXX";
    FILE *f      = fdopen(mkstemp(path), "w");
    fputs("#define OPEN {\n"
          "#ifdef NOPE\n"
          "int pick(void) {\n"
          "#else\n"
          "int pick(void) {\n"
          "#endif\n"
          "    return 4;\n"
          "}\n"
          "#if 1\n"
          "int in_block = 6;\n"
          "char *split = \"a\\\n"
          "b\";\n"
          "#define NAME \"c\\\n"
          "d\"\n"
          "#endif\n"
          "int after = 1;\n",
          f);
    fclose(f);
    CHECK(cc_repl_load_file(&vm, path) == 0, "load");
    unlink(path);
    CHECK(eval("pick() + in_block + after") == 11, "multi-line conditionals");
    CHECK(eval("split[1] + sizeof NAME") == 'b' + 3, "a spliced literal");
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    cc_load_stdlib(&vm);
    cc_repl_init(&vm);

    test_directives();
    test_refused_unit();
    test_comptime_unit();
    test_loaded_file();

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl preprocess\n");
    return failed;
}
