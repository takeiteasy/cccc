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

// Host-side test for globals declared in one REPL unit and defined in a later
// one, and for what a refused unit leaves behind.

#include "internal.h"

#include <stdio.h>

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

static void test_later_definition(void) {
    run("extern int x;");
    run("int x = 5;");
    CHECK(eval("x") == 5, "extern then definition");

    run("int y;");
    run("int y = 7;");
    CHECK(eval("y") == 7, "tentative then definition");

    run("extern int *p;");
    run("int v = 3;");
    run("int *p = &v;");
    CHECK(eval("*p") == 3, "pointer initializer");

    run("extern int arr[2];");
    run("int get(void) { return arr[1]; }");
    run("int arr[2] = {8, 9};");
    CHECK(eval("get()") == 9, "code compiled earlier sees the initializer");
}

static void test_values_stay(void) {
    run("int g = 1;");
    eval("g = 99");
    run("int unrelated;");
    CHECK(eval("g") == 99, "an initializer is placed once");

    run("extern int h;");
    run("int h = 1;");
    eval("h = 50");
    run("extern int h;");
    CHECK(eval("h") == 50, "a redeclaration keeps the value");
}

static void test_refused_definition(void) {
    run("extern int w;");
    refused("int w = 5, z = nope;");
    CHECK(eval("w") == 0, "a refused unit writes nothing");
    run("int w = 6;");
    CHECK(eval("w") == 6, "definition after a refusal");

    run("extern int *wp;");
    refused("int *wp = &v, *wq = nope;");
    run("int *wp = &y;");
    CHECK(eval("*wp") == 7, "relocation after a refusal");

    refused("int q = nope;");
    run("int q = 1;");
    CHECK(eval("q") == 1, "a refused variable is forgotten");
    CHECK(eval("g") == 99, "its neighbours are untouched");

    refused("int fq(void) { return nope; }");
    run("int fq = 2;");
    CHECK(eval("fq") == 2, "a refused function's name is free");
}

static void test_refused_relocation(void) {
    run("extern int nv;");
    run("extern int *np;");
    refused("int *np = &nv;");
    CHECK(eval("np == 0") == 1, "the pointer's bytes are put back");
    run("int *np = &y;");
    CHECK(eval("*np") == 7, "definition after a refused relocation");
}

static void test_incomplete_array(void) {
    run("extern int a[];");
    run("int b = 9;");
    refused("int a[3];");
    refused("int a[3] = {1, 2, 3};");
    refused("int a[] = {1, 2, 3};");
    refused("extern int a[3];");
    CHECK(eval("b") == 9, "the neighbour is untouched");

    run("struct late;");
    run("struct late s;");
    run("struct late { int v; };");
    refused("struct late s = {1};");
    run("int after = 4;");
    CHECK(eval("after") == 4, "completing the type leaves the session usable");
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm);
    register_stdlib_functions(&vm);
    cc_repl_init(&vm);

    test_later_definition();
    test_values_stay();
    test_refused_definition();
    test_refused_relocation();
    test_incomplete_array();

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl globals\n");
    return failed;
}
