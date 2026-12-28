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

// Host-side test for comptime functions and variables in a REPL session.

#include "bytecode.h"
#include "lang.h"
#include "codegen.h"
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

static void test_operators(void) {
    refused("3 <=> 2");
    run("#include <cccc/operators.h>");
    CHECK(eval("3 <=> 2") == 1, "an operator of the header");
    run("struct Pt { int x, y; };");
    run("[[cccc::comptime]] Node *pt(void) {"
        " return MakeIntLiteral(TypeSize(^^Pt)); }");
    CHECK(eval("pt()") == 8, "^^ in comptime code");
    run("[[cccc::operator(\"<!>\", infix, 105)]] int minus(int a, int b) {"
        " return a - b; }");
    CHECK(eval("1 <!> 2") == -1, "a spelling of its own");
    run("int above_three(int n) { return n <=> 3; }");
    CHECK(eval("above_three(9)") == 1, "an operator in a function");
    run("typedef struct { int v; } Num;");
    refused("[[cccc::operator(\"+\")]] int broken(Num a, int b) { return nope; }");
    run("[[cccc::operator(\"+\")]] int add_num(Num a, int b) { return a.v + b; }");
    CHECK(eval("(Num){1} + 2") == 3, "an overload after a refused one");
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
    refused("int half_done(void) { int inner = 2; { return nope; } }");
    refused("inner");
    run("int half_done(int a) { return a; }");
    CHECK(eval("half_done(4)") == 4, "a refused function leaves its name free");
    refused("broken()");
    CHECK(eval("ct()") == 7, "the earlier program still expands");
    run("int no_body(int);");
    Pc text = vm.text_ptr;
    refused("[[cccc::comptime]] Node *calls_no_body(void) {"
            " return MakeIntLiteral(no_body(1)); }");
    refused("[[cccc::comptime]] Node *takes_no_body(void) {"
            " int (*p)(int) = no_body; return MakeIntLiteral(p != 0); }");
    refused("[[cccc::comptime]] Node *static_no_body(void) {"
            " static int (*p)(int) = no_body; return MakeIntLiteral(p != 0); }");
    CHECK(eval("ct()") == 7, "after a function with no body");
    CHECK(vm.text_ptr == text, "refused comptime code reclaimed: %u -> %u",
          text, vm.text_ptr);
    refused("#if 1\n[[cccc::comptime]] Node *ct(void) {"
            " return MakeIntLiteral(1); }\nint bad = nope;\n#endif");
    CHECK(eval("ct()") == 7, "a refused redefinition");
}

// Comptime code sees a copy of a session global made from its initializer.
static void test_session_globals(void) {
    run("int sg = 40;");
    run("[[cccc::comptime]] Node *read_sg(void) {"
        " return MakeIntLiteral(sg + 2); }");
    CHECK(eval("read_sg()") == 42, "an initialized global");
    run("int sz;");
    run("[[cccc::comptime]] Node *read_sz(void) {"
        " return MakeIntLiteral(sz); }");
    CHECK(eval("read_sz()") == 0, "an uninitialized global");
    run("int sl = 9; [[cccc::comptime]] Node *read_sl(void) {"
        " return MakeIntLiteral(sl); }");
    CHECK(eval("read_sl()") == 9, "a global of the same line");

    eval("sg = 50");
    run("[[cccc::comptime]] Node *reread_sg(void) {"
        " return MakeIntLiteral(sg); }");
    CHECK(eval("reread_sg()") == 40, "the initializer's value, not the live one");

    run("int *sp = &sg;");
    refused("[[cccc::comptime]] Node *read_sp(void) {"
            " return MakeIntLiteral(sp != 0); }");
    refused("int lost = 3; int bad = nope;");
    refused("[[cccc::comptime]] Node *read_lost(void) {"
            " return MakeIntLiteral(lost); }");

    char  path[] = "/tmp/cccc-repl-glob-XXXXXX";
    FILE *f      = fdopen(mkstemp(path), "w");
    fputs("int loaded_g = 17;\n", f);
    fclose(f);
    CHECK(cc_repl_load_file(&vm, path) == 0, "load");
    unlink(path);
    run("[[cccc::comptime]] Node *read_loaded(void) {"
        " return MakeIntLiteral(loaded_g); }");
    CHECK(eval("read_loaded()") == 17, "a global of a loaded file");
}

// Comptime code gets a copy of a session function when it is rebuilt.
static void test_session_functions(void) {
    run("int add(int a, int b) { return a + b; }");
    run("[[cccc::comptime]] Node *call_add(void) {"
        " return MakeIntLiteral(add(40, 2)); }");
    CHECK(eval("call_add()") == 42, "a session function");
    CHECK(eval("add(1, 2)") == 3, "the runtime function is unchanged");

    run("int base = 2;");
    run("int twice(int a) { return add(a, a) + base; }");
    run("[[cccc::comptime]] Node *call_twice(void) {"
        " return MakeIntLiteral(twice(20)); }");
    CHECK(eval("call_twice()") == 42, "a helper calling a helper and a global");

    run("#include <string.h>");
    run("[[cccc::comptime]] Node *call_strlen(void) {"
        " return MakeIntLiteral(strlen(\"abc\")); }");
    CHECK(eval("call_strlen()") == 3, "a host function");

    run("int ver(void) { return 1; }");
    run("[[cccc::comptime]] Node *read_ver(void) {"
        " return MakeIntLiteral(ver()); }");
    CHECK(eval("read_ver()") == 1, "before a redefinition");
    run("int ver(void) { return 2; }");
    CHECK(eval("read_ver()") == 1, "a redefinition waits for a rebuild");
    run("[[cccc::comptime]] Node *read_ver2(void) {"
        " return MakeIntLiteral(ver()); }");
    CHECK(eval("read_ver2()") == 2, "a rebuild sees the redefinition");
}

// Comptime code that runs while the line is parsed.
static void test_parse_time(void) {
    run("int sized[ct()];");
    CHECK(eval("(int)(sizeof sized / sizeof sized[0])") == 7, "an array size");
    Pc top = vm.text_ptr;
    run("enum { SEVEN = ct() };");
    CHECK(vm.text_ptr == top, "the comptime code is given back");
    CHECK(eval("SEVEN") == 7, "an enumerator");
    run("[[cccc::comptime]] Node *three(void) { return MakeIntLiteral(3); }"
        " int both[three()];");
    CHECK(eval("(int)(sizeof both / sizeof both[0])") == 3,
          "a call to a function of the same line");

    run("[[cccc::comptime(attribute(\"mk\"))]] void mk(AttrTarget *t) {"
        " Obj *f = MakeFunction(\"from_attr\", GetType(\"int\"));"
        " WithFn(f) { FnSetBody(f, MakeReturn(MakeIntLiteral(11))); }"
        " PublishNode(f); }");
    run("@mk struct Tagged { int x; };");
    CHECK(eval("from_attr()") == 11, "an attribute handler");

    run("[[cccc::comptime]] Node *sum_hook(Node *recv, ...) {"
        " return MakeMember(recv, \"x\"); }");
    run("[[cccc::comptime(attribute(\"hooks\"))]] void hooks(AttrTarget *t) {"
        " RegisterMemberHook(AttrTargetType(t), \"sum\","
        " __cccc_reflect(sum_hook)); }");
    run("struct @hooks H { int x; };");
    run("struct H h = {13};");
    CHECK(eval("h.sum()") == 13, "a member hook");

    // The first comptime run of the line comes halfway through a body.
    run("void drop(int *p) { (void)p; }");
    run("int jumps(int n) {"
        "    __attribute__((cleanup(drop))) int c = 0; int r = 0;"
        "    for (;;) { switch (n) { case ct(): r = 1; goto out;"
        "                            default: break; } break; }"
        " out: return r + c; }");
    CHECK(eval("jumps(7) * 10 + jumps(0)") == 10, "a call in a case label");
    run("int hooked(void) { struct H v = {5}; int i = 0;"
        " again: if (i++ < 1) goto again; return v.sum() + i; }");
    CHECK(eval("hooked()") == 7, "a member hook in a body");

    refused("int bad[ct()]; int worse = nope;");
    refused("int none[missing()];");
    CHECK(eval("ct()") == 7, "after a failed parse-time call");
    run("int again[ct()];");
    CHECK(eval("(int)(sizeof again / sizeof again[0])") == 7,
          "a parse-time call after a failure");
    CHECK(vm.compiler.num_dead_marks == 0, "no code left behind");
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
            "int read_file(void) { return from_file(); }\n"
            "int file_array[from_file() - from_file() + 4];\n"
            "int file_count(void) { return sizeof file_array /"
            " sizeof file_array[0]; }\n",
            value);
    fclose(f);
}

static void test_loaded_file(void) {
    char path[] = "/tmp/cccc-repl-ct-XXXXXX";
    close(mkstemp(path));
    write_file(path, 20);
    CHECK(cc_repl_load_file(&vm, path) == 0, "load");
    CHECK(eval("read_file()") == 20, "a loaded comptime function");
    CHECK(eval("file_count()") == 4, "a loaded array size");
    write_file(path, 22);
    CHECK(cc_debug_reload(&vm, path) == 0, "reload");
    CHECK(eval("read_file()") == 22, "a reloaded comptime function");
    CHECK(vm.compiler.num_dead_marks == 0, "no code left by a reload");
    unlink(path);
}

static void test_syntax_macros(void) {
    run("[[cccc::comptime(syntax(\"forty\"))]]\n"
        "Token *forty(TokCursor *c) { return `40`; }");
    CHECK(eval("forty + 2") == 42, "a use on a later line");
    run("int uses_forty(void) { return forty; }");
    run("[[cccc::comptime(syntax(\"unless ($cond:expr) $body:block\"))]]\n"
        "Token *unless(Token *cond, Token *body) {"
        " return `if (!(${cond})) ${body}`; }\n"
        "int sign(int n) { unless (n > 0) { return -1; } return 1; }");
    CHECK(eval("sign(-3) * 10 + sign(3)") == -9, "a pattern case, same line");
    run("[[cccc::comptime(syntax(\"forty\"))]]\n"
        "Token *forty(TokCursor *c) { return `41`; }");
    CHECK(eval("forty") == 41, "a redefinition");
    CHECK(eval("uses_forty()") == 40, "compiled code keeps its expansion");

    run("[[cccc::comptime(syntax(\"made\"))]]\n"
        "Token *made(TokCursor *c) {"
        " Obj *fn = MakeFunction(\"made_fn\", GetType(\"int\"));"
        " FnSetBody(fn, MakeReturn(MakeIntLiteral(9)));"
        " return `made_fn()`; }");
    CHECK(eval("made") == 9, "a handler's AST builders");
    CHECK(eval("made_fn()") == 9, "what they built stays");

    refused("[[cccc::comptime(syntax(\"gone\"))]]\n"
            "Token *gone(TokCursor *c) { return `1`; }\n"
            "int no_such = missing;");
    run("int gone = 5;");
    CHECK(eval("gone") == 5, "a refused line takes its syntax macro back");
}

static void test_thread_locals_stay(void) {
    run("_Thread_local int mine = 1;");
    eval("mine = 11");
    run("[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }");
    CHECK(eval("two() + mine") == 13, "comptime code leaves its value");
}

static void test_pragma_handlers(void) {
    run("[[cccc::comptime(pragma(\"demo\", \"getter\"))]]\n"
        "Token *getter(TokCursor *args) {"
        " Token *name = TokExpectIdent(args);"
        " return `int ${name}(void) { return ${TokRest(args)}; }`; }");
    run("#pragma demo getter answer 6 * 7");
    CHECK(eval("answer()") == 42, "a line pragma");
    run("[[cccc::comptime(pragma(\"demo\", \"twice\"))]]\n"
        "Token *repeat_block(TokCursor *args, Token *body) {"
        " return `${body} ${body}`; }");
    run("int twice_count(void) {\n"
        "    int n = 0;\n"
        "#pragma demo twice begin\n"
        "    n++;\n"
        "#pragma demo twice end\n"
        "    return n;\n"
        "}");
    CHECK(eval("twice_count()") == 2, "a block pragma");
    refused("#pragma demo missing");
}

int main(void) {
    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    cc_load_stdlib(&vm);
    cc_repl_init(&vm);
    run("#pragma cccc comptime include <cccc/reflection.h>");

    test_calls();
    test_session_types();
    test_session_globals();
    test_session_functions();
    test_variables();
    test_generators();
    test_operators();
    test_refused();
    test_parse_time();
    test_loaded_generator();
    test_loaded_file();
    test_syntax_macros();
    test_thread_locals_stay();
    test_pragma_handlers();

    cc_destroy(&vm);
    if (!failed)
        printf("PASS: repl comptime\n");
    return failed;
}
