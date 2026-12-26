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

// Host-side test for cc_debug_reload: a file loaded into a REPL session is
// edited on disk and reloaded.

#include "comptime_policy.h"
#include "bytecode.h"
#include "lang.h"
#include "codegen.h"
#include "vm_runtime.h"
#include "tooling.h"
#include "tooling.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/wait.h>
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
static char           dir[512];

static long long eval(const char *expr) {
    long long v  = -999999;
    int       rc = cc_repl_eval(&vm, expr, &v);
    CHECK(rc == 0, "eval failed: %s", expr);
    return v;
}

static char *path_of(const char *name) {
    static char paths[8][640];
    static int  next;
    char       *p = paths[next++ % 8];
    snprintf(p, 640, "%s/%s", dir, name);
    return p;
}

static char *write_file(const char *name, const char *text) {
    char *path = path_of(name);
    FILE *f    = fopen(path, "w");
    CHECK(f != NULL, "write %s", path);
    if (f) {
        if (strstr(text, "cccc::comptime"))
            fputs("#pragma cccc comptime include <cccc/reflection.h>\n", f);
        fputs(text, f);
        fclose(f);
    }
    return path;
}

static int input_file_count(void) {
    int n = 0;
    while (vm.compiler.input_files && vm.compiler.input_files[n])
        n++;
    return n;
}

static void load(const char *path) {
    CHECK(cc_repl_load_file(&vm, path) == 0, "load %s", path);
}

static void test_changed_and_kept(void) {
    char *p = write_file("a.c", "int counter = 5;\n"
                                "int bump(void) { return ++counter; }\n"
                                "int stable(int x) { return x * 2; }\n"
                                "int twice(int x) { return stable(x); }\n"
                                "int gone(void) { return 1; }\n");
    load(p);
    CHECK(eval("bump()") == 6, "initial bump");

    Pc  stable_pc = cc_find_function_entry(&vm, "stable");
    int keep_bp = cc_add_breakpoint(&vm, cc_find_function_entry(&vm, "twice"));
    int drop_bp = cc_add_breakpoint(&vm, cc_find_function_entry(&vm, "bump"));
    Pc  keep_pc = vm.dbg.breakpoints[keep_bp].pc;
    write_file("a.c", "int counter = 1000;\n"
                      "int bump(void) { counter += 10; return counter; }\n"
                      "int stable(int x) { return x * 2; }\n"
                      "int twice(int x) { return stable(x); }\n"
                      "int added(void) { return 7; }\n"
                      "int newglobal = 3;\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload");
    CHECK(vm.dbg.breakpoints[keep_bp].enabled &&
              vm.dbg.breakpoints[keep_bp].pc == keep_pc,
          "breakpoint in an unchanged function stays");
    CHECK(!vm.dbg.breakpoints[drop_bp].enabled,
          "breakpoint in a replaced body is dropped");
    cc_remove_breakpoint(&vm, keep_bp);
    CHECK(eval("bump()") == 16, "changed body runs, counter keeps its value");
    CHECK(eval("counter") == 16, "global keeps its value");
    CHECK(eval("twice(4)") == 8, "unchanged function still works");
    CHECK(cc_find_function_entry(&vm, "stable") == stable_pc,
          "unchanged function keeps its entry");
    CHECK(eval("added()") == 7, "new function is callable");
    CHECK(eval("newglobal") == 3, "new global is initialized");
    CHECK(eval("gone()") == 1, "removed function stays");

    // A second reload of the same text changes nothing.
    int files = input_file_count();
    CHECK(cc_debug_reload(&vm, p) == 0, "reload again");
    for (int i = 0; i < 5; i++)
        cc_debug_reload(&vm, p);
    CHECK(input_file_count() == files, "reloads reuse the input_files entry");
    CHECK(eval("bump()") == 26, "second reload keeps state");
    CHECK(eval("twice(5)") == 10, "unchanged after two reloads");
}

static void test_reload_adds_initializer(void) {
    char *p = write_file("n.c", "int tally;\n"
                                "int read_tally(void) { return tally; }\n");
    load(p);
    eval("tally = 99");
    write_file("n.c", "int tally = 5;\n"
                      "int read_tally(void) { return tally; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload adds an initializer");
    CHECK(cc_repl_eval(&vm, "int tally_after;", NULL) == 0, "later unit");
    CHECK(eval("read_tally()") == 99, "the value is kept");
}

static void test_reload_adds_storage(void) {
    char *p = write_file("st.c", "int st_read(void) { return 0; }\n");
    load(p);
    write_file("st.c", "_Thread_local int st_tls = 6;\n"
                       "extern int st_arr[];\n"
                       "int st_read(void) { return st_tls + (st_arr != 0); }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload adds a thread-local");
    CHECK(eval("st_read()") == 7, "the thread-local is initialized");
    int slots = vm.unsized_slots;
    CHECK(cc_debug_reload(&vm, p) == 0, "reload again");
    CHECK(vm.unsized_slots == slots, "an unchanged extern keeps its slot");
}

static void test_reload_sizes_array(void) {
    char *p = write_file("sz.c", "extern int sz_a[];\n"
                                 "int sz_b = 9;\n"
                                 "int sz_put(void) { return sz_b; }\n");
    load(p);
    write_file("sz.c", "extern int sz_a[1000000];\n"
                       "int sz_b = 9;\n"
                       "int sz_put(void) { sz_a[999999] = 1; return 0; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "an array over the headroom");
    CHECK(eval("sz_put()") == 9, "the old body stays");
    write_file("sz.c", "extern int sz_a[3];\n"
                       "int sz_b = 9;\n"
                       "int sz_put(void) { sz_a[2] = 1; return sz_b; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "an array that fits");
    CHECK(eval("sz_put()") == 9, "the neighbour is untouched");
}

static void test_reload_keeps_file_names(void) {
    char *p = write_file("own.c", "int own(void) { return 1; }\n");
    load(p);
    write_file("own.c", "int own(void) { return 2; }\n"
                        "int own_added(void) { return 3; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload adds a function");
    char *other = write_file("stranger.c", "int stranger(void) { return 1; }\n");
    CHECK(cc_debug_reload(&vm, other) != 0,
          "the added function does not make another file part of the program");
}

static void test_refused_parse_keeps_weak(void) {
    char *p = write_file("wk.c", "int wk_pad(void) { return 0; }\n");
    load(p);
    const char *weak[] = {"[[gnu::weak]]", "__attribute__((weak))"};
    for (int i = 0; i < 2; i++) {
        write_file("wk.c", "int wk_pad(void) { return 0; }\nint wk_n(\n");
        CHECK(cc_debug_reload(&vm, p) != 0, "parameter-list error refused: %d",
              i);
        CHECK(!vm.compiler.in_type_lookahead,
              "a refused reload leaves no lookahead: %d", i);
        char text[256];
        snprintf(text, sizeof(text),
                 "%s int wk_maybe%d(void);\n"
                 "int wk_pad(void) { return wk_maybe%d ? 1 : 2; }\n",
                 weak[i], i, i);
        write_file("wk.c", text);
        CHECK(cc_debug_reload(&vm, p) == 0, "weak function reloads: %d", i);
        CHECK(eval("wk_pad()") == 2, "the weak function is null: %d", i);
    }

    CHECK(cc_repl_eval(&vm, "int wk_r(;", NULL) != 0, "bad REPL line refused");
    CHECK(!vm.compiler.in_type_lookahead, "a refused line leaves no lookahead");
    CHECK(cc_repl_eval(&vm, "[[gnu::weak]] int wk_rm(void);", NULL) == 0,
          "weak declaration after a refused line");
    CHECK(eval("&wk_rm == 0") == 1, "the weak declaration is null");
}

#define ATTR_HANDLER                                                           \
    "[[cccc::comptime(attribute(\"weight\"))]] void weight_member(\n"           \
    "    AttrTarget *target, Node *w) {\n"                                      \
    "  if (!StringLiteralValue(w)[0]) MacroErrorAt(0, \"empty weight\");\n"      \
    "}\n"

// A handler that rejects its member ends the drain early: the next reload
// must still run handlers.
static void test_refused_attr_handler_keeps_draining(void) {
    char *p = write_file("ah.c", ATTR_HANDLER
                         "struct AhS { int a @weight(\"x\"); };\n"
                         "int ah_pad(void) { return 0; }\n");
    load(p);
    for (int i = 0; i < 2; i++) {
        write_file("ah.c", ATTR_HANDLER
                   "struct AhS { int a @weight(\"\"); };\n"
                   "int ah_pad(void) { return 0; }\n");
        CHECK(cc_debug_reload(&vm, p) != 0,
              "a handler that rejects its member refuses the reload: %d", i);
        CHECK(!vm.compiler.draining_attrs,
              "a refused reload leaves no drain open: %d", i);
    }
    write_file("ah.c", ATTR_HANDLER
               "struct AhS { int a @weight(\"x\"); int b(; };\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "a broken struct refused");
    CHECK(!vm.compiler.pending_attrs,
          "a refused reload leaves no member attribute queued");
    write_file("ah.c", ATTR_HANDLER
               "struct AhS { int a @weight(\"x\"); };\n"
               "int ah_pad(void) { return 1; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "a valid member reloads");
    CHECK(eval("ah_pad()") == 1, "the new body runs");
}

static void test_reload_keeps_thread_local_static(void) {
    char *p = write_file(
        "tls.c", "int tls_bump(void) { static _Thread_local int n; "
                 "return ++n; }\n");
    load(p);
    eval("tls_bump()");
    CHECK(eval("tls_bump()") == 2, "thread-local static counts");
    write_file("tls.c", "int tls_bump(void) { static _Thread_local int n; "
                        "return ++n + 100; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload a changed body");
    CHECK(eval("tls_bump()") == 103, "the thread-local static is kept");
    size_t tls = vm.tls_template_size;
    write_file("tls.c", "int tls_bump(void) { static _Thread_local int n; "
                        "return ++n + 200; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload again");
    CHECK(vm.tls_template_size == tls, "no new thread-local storage");
    CHECK(eval("tls_bump()") == 204, "still kept");
}

static void test_reload_defines_extern(void) {
    char *p = write_file("ex.c", "extern int ex_x;\n"
                                 "int ex_get(void) { return ex_x; }\n");
    load(p);
    write_file("ex.c", "int ex_x = 5;\n"
                       "int ex_get(void) { return ex_x; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload defines the extern");
    CHECK(eval("ex_get()") == 5, "an unchanged function sees the definition");
    CHECK(eval("ex_x") == 5, "the variable holds its initializer");
    eval("ex_x = 9");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload again");
    CHECK(eval("ex_get()") == 9, "the live value is kept");

    write_file("ex.c", "int ex_x = 5;\n"
                       "int *ex_px = &ex_x;\n"
                       "int ex_get(void) { return ex_x + 1; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "a new pointer to it and a new body");
    CHECK(eval("*ex_px") == 9 && eval("ex_get()") == 10, "both see one object");

    p = write_file("ey.c", "extern int ey_x;\n"
                           "int ey_get(void) { return ey_x; }\n");
    load(p);
    write_file("ey.c", "long ey_x = 5;\n"
                       "int ey_get(void) { return ey_x; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "a definition of another type refused");
    write_file("ey.c", "int ey_x = 5;\n"
                       "int ey_get(void) { return ey_nowhere(); }\n"
                       "int ey_nowhere(void);\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "an undefined function refused");
    write_file("ey.c", "int ey_x = 7;\n"
                       "int ey_get(void) { return ey_x; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "defined after a refusal");
    CHECK(eval("ey_get()") == 7, "the refusal left no value behind");

    p = write_file("ez.c", "extern int *ez_p;\n"
                           "int ez_get(void) { return ez_p ? *ez_p : -1; }\n");
    load(p);
    CHECK(eval("ez_get()") == -1, "the declaration is null");
    write_file("ez.c", "int ez_y = 3;\n"
                       "int *ez_p = &ez_y;\n"
                       "int ez_get(void) { return ez_p ? *ez_p : -1; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "a pointer definition");
    CHECK(eval("ez_get()") == 3, "its relocation is applied");

    p = write_file("eu.c", "extern int eu_a[];\n"
                           "int eu_get(void) { return eu_a[2]; }\n");
    load(p);
    write_file("eu.c", "int eu_a[3] = {1, 2, 3};\n"
                       "int eu_get(void) { return eu_a[2]; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "an incomplete array is defined");
    CHECK(eval("eu_get()") == 3, "the array is initialized in place");

    p = write_file("ew.c", "[[gnu::weak]] extern int ew_x;\n"
                           "int ew_get(void) { return &ew_x ? ew_x : -1; }\n");
    load(p);
    CHECK(eval("ew_get()") == -1, "the weak declaration is null");
    write_file("ew.c", "int ew_x = 4;\n"
                       "int ew_get(void) { return &ew_x ? ew_x : -1; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "a weak declaration is defined");
    CHECK(eval("ew_x") == 4, "the definition holds its value");
}

static void test_refusals(void) {
    char *p = write_file("b.c", "struct P { int x; };\n"
                                "int gv = 4;\n"
                                "int getx(struct P *p) { return p->x; }\n"
                                "int sig(int a) { return a; }\n");
    load(p);

    write_file("b.c", "struct P { int x; int y; };\n"
                      "int gv = 4;\n"
                      "int getx(struct P *p) { return p->x; }\n"
                      "int sig(int a) { return a; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "struct layout change refused");

    write_file("b.c", "struct P { int x; };\n"
                      "long gv = 4;\n"
                      "int getx(struct P *p) { return p->x; }\n"
                      "int sig(int a) { return a; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "global type change refused");

    write_file("b.c", "struct P { int x; };\n"
                      "int gv = 4;\n"
                      "int getx(struct P *p) { return p->x; }\n"
                      "long sig(int a, int b) { return a + b; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "signature change refused");

    write_file("b.c", "int nonsense(\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "parse error refused");

    CHECK(eval("sig(9)") == 9 && eval("gv") == 4, "session unchanged");

    CHECK(cc_debug_reload(&vm, path_of("nothere.c")) != 0,
          "missing file refused");
    char *other = write_file("other.c", "int other(void) { return 1; }\n");
    CHECK(cc_debug_reload(&vm, other) != 0, "foreign file refused");
}

#define UNDEF_HEAD                                                             \
    "int nowhere(void);\n"                                                     \
    "[[gnu::weak]] int maybe(void);\n"

static void test_undefined(void) {
    char *p = write_file("u.c", UNDEF_HEAD "int pad(void) { return 0; }\n");
    load(p);

    const char *bad[] = {
        "int pad(void) { return nowhere(); }\n",
        "int pad(void) { int (*f)(void) = nowhere; return f != 0; }\n",
        "int (*gp)(void) = nowhere;\nint pad(void) { return 1; }\n",
        "extern int gone_g;\nint *gq = &gone_g;\n"
        "int pad(void) { return 1; }\n",
    };
    for (int i = 0; i < 4; i++) {
        char text[512];
        snprintf(text, sizeof(text), UNDEF_HEAD "%s", bad[i]);
        write_file("u.c", text);
        CHECK(cc_debug_reload(&vm, p) != 0, "undefined function refused: %d",
              i);
        CHECK(vm.error_count == 0, "diagnostics are cleared");
        CHECK(eval("pad()") == 0, "the old body stays: %d", i);
    }
    long long v;
    CHECK(cc_repl_eval(&vm, "int u(void) { return nowhere(); }", &v) != 0,
          "undefined function in a declaration rejected");
    CHECK(cc_repl_eval(&vm, "nowhere()", &v) != 0,
          "undefined function in an expression rejected");
    CHECK(eval("pad()") == 0, "the session continues");

    // A refused declaration gives back its code and data, and a prototype it
    // completed is a prototype again.
    CHECK(cc_redefine_function(&vm, "int pro(void);") == 0, "prototype");
    Pc    text = vm.text_ptr;
    char *data = vm.data_ptr;
    int    syms = vm.dbg.num_debug_symbols;
    size_t tls  = vm.tls_template_size;
    CHECK(cc_redefine_function(
              &vm, "int ug = 7;\n"
                   "thread_local int ut = 3;\n"
                   "int pro(void) { int k = nowhere(); "
                   "return k + ug + *\"x\"; }") != 0,
          "undefined function refused with data");
    CHECK(vm.text_ptr == text, "refused code is given back");
    CHECK(vm.data_ptr == data, "refused data is given back");
    CHECK(vm.dbg.num_debug_symbols == syms, "refused symbols are dropped");
    CHECK(vm.tls_template_size == tls, "refused thread storage is given back");
    CHECK(cc_repl_eval(&vm, "pro()", &v) != 0,
          "the refused definition is not callable");
    CHECK(cc_redefine_function(&vm, "int pro(void) { return 5; }") == 0,
          "defined after a refusal");
    CHECK(eval("pro()") == 5, "the later definition runs");

    write_file("u.c",
               UNDEF_HEAD "int pad(void) { return maybe ? 1 : 2; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "weak undefined function reloads");
    CHECK(eval("pad()") == 2, "a weak undefined function is null");
}

// A program compiled from a file, which reloads itself from a host hook
// while it runs. main is the running frame and stays in its old body.
static const char *hook_path;

static long long hook(void) {
    write_file("h.h", "#ifndef H_H\n#define H_H\n#define K 4\n#endif\n");
    write_file("c.c",
               "#include \"h.h\"\n"
               "static int hits;\n"
               "int reload_hook(void);\n"
               "int count(void) { static int local; return (++hits + ++local) "
               "* 10; }\n"
               "int k(void) { return K; }\n"
               "int plain(void) { return 1; }\n"
               "int main(void) {\n"
               "  int a = count();\n"
               "  int b = k();\n"
               "  reload_hook();\n"
               "  int c = count();\n"
               "  int d = k();\n"
               "  return a + b * 100 + c * 1000 + d * 10000 + plain();\n"
               "}\n");
    CHECK(cc_debug_reload(&vm, hook_path) == 0,
          "reload from a running program");
    return 0;
}

static int thread_local_hook(void) {
    write_file("tl.c", "int tl_hook(void);\n"
                       "_Thread_local int kept = 1;\n"
                       "_Thread_local int added = 6;\n"
                       "int get(void) { return added; }\n"
                       "int main(void) {\n"
                       "  kept = 5;\n"
                       "  tl_hook();\n"
                       "  return get() * 10 + kept;\n"
                       "}\n");
    CHECK(cc_debug_reload(&vm, hook_path) == 0, "reload adds a thread-local");
    return 0;
}

static void test_running_program(void) {
    write_file("h.h", "#ifndef H_H\n#define H_H\n#define K 3\n#endif\n");
    hook_path =
        write_file("c.c", "#include \"h.h\"\n"
                          "static int hits;\n"
                          "int reload_hook(void);\n"
                          "int count(void) { static int local; return "
                          "++hits + ++local; }\n"
                          "int k(void) { return K; }\n"
                          "int plain(void) { return 1; }\n"
                          "int main(void) {\n"
                          "  int a = count();\n"
                          "  int b = k();\n"
                          "  reload_hook();\n"
                          "  int c = count();\n"
                          "  int d = k();\n"
                          "  return a + b * 100 + c * 1000 + d * 10000 + "
                          "plain();\n"
                          "}\n");

    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)hook, 0, 0);

    Token *tok = cc_preprocess(&vm, hook_path);
    CHECK(tok != NULL, "preprocess");
    Obj *prog   = cc_parse(&vm, tok);
    Obj *merged = cc_link_progs(&vm, &prog, 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);

    // a = 2, b = 3, then count() = (2 + 2) * 10, k() = 4, plain() = 1.
    int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
    CHECK(rc == 2 + 300 + 40000 + 40000 + 1, "program result %d", rc);
    cc_destroy(&vm);
}

// A program already running has its thread-local segment: a reload grows it.
static void test_running_program_thread_local(void) {
    hook_path = write_file("tl.c", "int tl_hook(void);\n"
                                   "_Thread_local int kept = 1;\n"
                                   "int get(void) { return 0; }\n"
                                   "int main(void) {\n"
                                   "  kept = 5;\n"
                                   "  tl_hook();\n"
                                   "  return get() * 10 + kept;\n"
                                   "}\n");
    cc_init(&vm, 0);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "tl_hook", (void *)thread_local_hook, 0, 0);

    Token *tok    = cc_preprocess(&vm, hook_path);
    Obj   *prog   = cc_parse(&vm, tok);
    Obj   *merged = cc_link_progs(&vm, &prog, 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);

    int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
    CHECK(rc == 65, "program result %d", rc);
    cc_destroy(&vm);
}

// A program thread that wakes while a reload's comptime code waits on a thread
// of its own runs as program code: it returns through the frames it entered
// before the reload.
#define PARKED_WORKER(f_body)                                                  \
    "#include <threads.h>\n"                                                   \
    "#include <time.h>\n"                                                      \
    "int parked_hook(void);\n"                                                 \
    "mtx_t m;\n"                                                               \
    "volatile int parked;\n"                                                   \
    "[[cccc::comptime]] int ct_nap(void *p) {\n"                               \
    "  struct timespec d = {0, 50000000};\n"                                   \
    "  thrd_sleep(&d, 0);\n"                                                   \
    "  return 7;\n"                                                            \
    "}\n"                                                                      \
    "[[cccc::comptime]] Node *ct_join(void) {\n"                               \
    "  thrd_t t;\n"                                                            \
    "  int r = 0;\n"                                                           \
    "  thrd_create(&t, ct_nap, 0);\n"                                          \
    "  thrd_join(t, &r);\n"                                                    \
    "  return MakeIntLiteral(r);\n"                                            \
    "}\n"                                                                      \
    "int f(void) { return " f_body "; }\n"                                     \
    "int inner(void) { parked = 1; mtx_lock(&m); mtx_unlock(&m); return 5; }\n" \
    "int outer(void *p) { return inner() + 1; }\n"                             \
    "int main(void) {\n"                                                       \
    "  thrd_t w;\n"                                                            \
    "  int r = 0;\n"                                                           \
    "  mtx_init(&m, mtx_plain);\n"                                             \
    "  mtx_lock(&m);\n"                                                        \
    "  thrd_create(&w, outer, 0);\n"                                           \
    "  while (!parked) thrd_yield();\n"                                        \
    "  mtx_unlock(&m);\n"                                                      \
    "  parked_hook();\n"                                                       \
    "  thrd_join(w, &r);\n"                                                    \
    "  return r * 10 + f();\n"                                                 \
    "}\n"

static int parked_hook(void) {
    write_file("parked.c", PARKED_WORKER("ct_join()"));
    CHECK(cc_debug_reload(&vm, hook_path) == 0,
          "reload while a program thread is parked");
    return 0;
}

static void test_parked_thread_during_comptime(void) {
    pid_t child = fork();
    if (child == 0) {
        alarm(30);
        hook_path = write_file("parked.c", PARKED_WORKER("0"));
        cc_init(&vm, 0);
        init_mode_macros(&vm, NULL);
        register_stdlib_functions(&vm);
        register_threads_functions(&vm);
        cc_tooling(&vm)->comptime_allow = 1u << CT_THREAD;
        cc_register_cfunc(&vm, "parked_hook", (void *)parked_hook, 0, 0);

        Token *tok    = cc_preprocess(&vm, hook_path);
        Obj   *prog   = cc_parse(&vm, tok);
        Obj   *merged = cc_link_progs(&vm, &prog, 1);
        cc_expand_macros(&vm, merged);
        cc_compile(&vm, merged);

        // The worker returns 6; f() is the comptime thread's 7.
        int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
        CHECK(rc == 67, "program result %d", rc);
        cc_destroy(&vm);
        _exit(failed);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "a parked program thread during comptime (status %d)", status);
}

// A comptime run's threads end with it, here a failed one: each quits when it
// next takes the GIL, without touching the paused program's state.
#define ABANDONED(f_body)                                                      \
    "#include <threads.h>\n"                                                   \
    "int abandon_hook(void);\n"                                                \
    "[[cccc::comptime]] int ct_spin(void *p) { for (;;) thrd_yield(); }\n"     \
    "[[cccc::comptime]] Node *ct_fail(void) {\n"                               \
    "  thrd_t t;\n"                                                            \
    "  thrd_create(&t, ct_spin, 0);\n"                                         \
    "  GetType(\"nope\");\n"                                                   \
    "  return MakeIntLiteral(1);\n"                                            \
    "}\n"                                                                      \
    "int f(void) { return " f_body "; }\n"                                     \
    "int main(void) { abandon_hook(); return f(); }\n"

static int abandon_hook(void) {
    write_file("abandon.c", ABANDONED("ct_fail()"));
    CHECK(cc_debug_reload(&vm, hook_path) != 0, "the comptime error refuses");
    CHECK(cccc_thrd_any_live(&vm), "its thread waits for the GIL");
    return 0;
}

static void test_failed_comptime_abandons_threads(void) {
    pid_t child = fork();
    if (child == 0) {
        alarm(30);
        hook_path = write_file("abandon.c", ABANDONED("3"));
        cc_init(&vm, 0);
        init_mode_macros(&vm, NULL);
        register_stdlib_functions(&vm);
        register_threads_functions(&vm);
        cc_tooling(&vm)->comptime_allow = 1u << CT_THREAD;
        cc_register_cfunc(&vm, "abandon_hook", (void *)abandon_hook, 0, 0);

        Token *tok    = cc_preprocess(&vm, hook_path);
        Obj   *prog   = cc_parse(&vm, tok);
        Obj   *merged = cc_link_progs(&vm, &prog, 1);
        cc_expand_macros(&vm, merged);
        cc_compile(&vm, merged);

        int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
        CHECK(rc == 3, "the program keeps its old f: %d", rc);
        for (int i = 0; i < 2000 && cccc_thrd_any_live(&vm); i++)
            usleep(1000);
        CHECK(!cccc_thrd_any_live(&vm), "the comptime thread ended");
        cc_destroy(&vm);
        _exit(failed);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "a failed comptime run ends its threads (status %d)", status);
}

// A comptime thread still asleep past teardown's wait exits when it wakes,
// without touching the destroyed VM.
static void test_teardown_orphans_sleeping_thread(void) {
    pid_t child = fork();
    if (child == 0) {
        alarm(30);
        char *path = write_file(
            "doze.c",
            "#include <threads.h>\n"
            "#include <time.h>\n"
            "[[cccc::comptime]] int ct_doze(void *p) {\n"
            "  struct timespec d = {0, 600000000};\n"
            "  thrd_sleep(&d, 0);\n"
            "  return 0;\n"
            "}\n"
            "[[cccc::comptime]] Node *ct_start(void) {\n"
            "  thrd_t t;\n"
            "  thrd_create(&t, ct_doze, 0);\n"
            "  thrd_detach(t);\n"
            "  struct timespec d = {0, 5000000};\n"
            "  thrd_sleep(&d, 0);\n"
            "  return MakeIntLiteral(1);\n"
            "}\n"
            "int main(void) { return ct_start(); }\n");
        cc_init(&vm, 0);
        init_mode_macros(&vm, NULL);
        register_stdlib_functions(&vm);
        register_threads_functions(&vm);
        cc_tooling(&vm)->comptime_allow = 1u << CT_THREAD;

        Token *tok    = cc_preprocess(&vm, path);
        Obj   *prog   = cc_parse(&vm, tok);
        Obj   *merged = cc_link_progs(&vm, &prog, 1);
        cc_expand_macros(&vm, merged);
        cc_compile(&vm, merged);
        CHECK(cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL) == 1, "program runs");
        cc_destroy(&vm);
        memset(&vm, 0xAB, sizeof(vm));
        usleep(1000000); // the thread wakes
        _exit(failed);
    }
    int status = -1;
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0,
          "an orphaned comptime thread wakes and exits (status %d)", status);
}

// The comptime code is regenerated for each expansion, so a reload or fix can
// call a live comptime function. A reload that changes or adds comptime code
// builds the comptime program again: statics and variables that still match
// keep their values, and the functions that call comptime code expand again.
static const char *ct_path;

static void write_ct(const char *comptime, const char *f, const char *g,
                     const char *extra) {
    char text[2048];
    snprintf(text, sizeof(text),
             "%s\n"
             "int f(void) { return %s; }\n"
             "int g(void) { return %s; }\n"
             "%s\n"
             "int reload_hook(void);\n"
             "int main(void) { reload_hook(); return f() + g(); }\n",
             comptime, f, g, extra);
    write_file("ct.c", text);
}

#define VAL(n)                                                                 \
    "[[cccc::comptime]] Node *val(void) { return MakeIntLiteral(" #n "); }\n"

static long long ct_hook(void) {
    const char *val42 = VAL(42);
    write_ct(val42, "val()", "2", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "unchanged comptime reloads");
    write_ct(val42, "val()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "reloads again");

    write_ct(val42, "val() + 1", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "new comptime call expands");
    CHECK(eval("f()") == 43, "f is val() + 1");
    CHECK(cc_redefine_function(&vm, "int f(void) { return val() + 5; }") == 0,
          "fix with a comptime call expands");
    CHECK(eval("f()") == 47, "f is val() + 5");
    CHECK(cc_redefine_function(&vm, "int f(void) { return val() + ; }") != 0,
          "fix with a parse error refused");

    write_ct(VAL(7), "val()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "changed comptime reloads");
    CHECK(eval("f()") == 7, "f expands the new body");
    CHECK(eval("g()") == 3, "g does not call comptime");

    write_ct(val42, "val()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "comptime changes back");
    CHECK(eval("f()") == 42, "an unchanged caller expands again");

    char both[512];
    snprintf(
        both, sizeof(both),
        "%s[[cccc::comptime]] Node *extra(void) { return MakeIntLiteral(1); }",
        val42);
    write_ct(both, "val() + extra()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "new comptime function");
    CHECK(eval("f()") == 43, "f calls the new function");

    char tick[512];
    snprintf(tick, sizeof(tick),
             "%s[[cccc::comptime]] Node *tick(void) { static int n = 10; "
             "return MakeIntLiteral(n++); }",
             val42);
    write_ct(tick, "tick()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "new comptime static");
    CHECK(eval("f()") == 10, "a new static is initialized");
    snprintf(
        tick, sizeof(tick),
        "%s[[cccc::comptime]] Node *tick(void) { static int n = 10; n += 5; "
        "return MakeIntLiteral(n); }",
        val42);
    write_ct(tick, "tick()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "changed comptime static");
    CHECK(eval("f()") == 16, "a static keeps its value: %lld", eval("f()"));

    snprintf(tick, sizeof(tick),
             "%s[[cccc::comptime]] Node *tick(void) { "
             "static _Thread_local int tl = 3; tl += 10; "
             "return MakeIntLiteral(tl); }",
             val42);
    write_ct(tick, "tick()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "comptime thread-local");
    CHECK(eval("f()") == 13, "comptime reads its thread-local: %lld",
          eval("f()"));
    snprintf(tick, sizeof(tick),
             "%s[[cccc::comptime]] Node *tick(void) { "
             "static _Thread_local int tl = 3; tl += 20; "
             "return MakeIntLiteral(tl); }",
             val42);
    write_ct(tick, "tick()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "changed comptime thread-local");
    CHECK(eval("f()") == 33, "a comptime thread-local keeps its value: %lld",
          eval("f()"));

    char var[512];
    snprintf(var, sizeof(var),
             "%s[[cccc::comptime]] int base = 100;\n"
             "[[cccc::comptime]] Node *getbase(void) { return "
             "MakeIntLiteral(GetComptimeInt(\"base\")); }",
             val42);
    write_ct(var, "getbase()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "new comptime variable");
    CHECK(eval("f()") == 100, "a new variable is initialized");
    snprintf(var, sizeof(var),
             "%s[[cccc::comptime]] int base = 200;\n"
             "[[cccc::comptime]] Node *getbase(void) { return "
             "MakeIntLiteral(GetComptimeInt(\"base\")); }",
             val42);
    write_ct(var, "getbase()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "changed comptime variable");
    CHECK(eval("f()") == 200, "an edited variable is initialized again");

    snprintf(
        var, sizeof(var),
        "%s[[cccc::comptime]] int th = 42;\n"
        "[[cccc::comptime]] Node *thp(void) { return GetComptimePtr(\"th\"); }",
        val42);
    write_ct(var, "*(int *)thp()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "comptime pointer reloads");
    CHECK(eval("f()") == 42, "a new variable has a shadow");

    char gen[1024];
    snprintf(gen, sizeof(gen),
             "%s[[cccc::comptime]] void mk(void) { Obj *fn = "
             "MakeFunction(\"gen_v\", "
             "GetType(\"int\")); WithFn(fn) { FnSetBody(fn, MakeReturn("
             "MakeIntLiteral(%%d))); } PublishNode(fn); }\n",
             val42);
    char gen7[1024], gen8[1024], genbad[1024];
    snprintf(gen7, sizeof(gen7), gen, 7);
    snprintf(gen8, sizeof(gen8), gen, 8);
    snprintf(genbad, sizeof(genbad),
             "%s[[cccc::comptime]] void mk(void) { Obj *fn = "
             "MakeFunction(\"gen_v\", "
             "GetType(\"long\")); WithFn(fn) { FnSetBody(fn, MakeReturn("
             "MakeIntLiteral(1))); } PublishNode(fn); }\n",
             val42);
    write_ct(gen7, "val()", "3", "mk();");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "file-scope call runs");
    CHECK(eval("gen_v()") == 7, "a generated function is added");
    write_ct(gen8, "val()", "3", "mk();");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "file-scope call runs again");
    CHECK(eval("gen_v()") == 8, "a generated function is redefined");
    write_ct(genbad, "val()", "3", "mk();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "generated signature change");
    CHECK(eval("gen_v()") == 8, "the generated function is as it was");
    write_ct(gen8, "val()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "call dropped");
    CHECK(eval("gen_v()") == 8, "the old generated function is kept");

    // A rebuilt comptime program still receives a file-scope call's arguments,
    // whether a variable or a function changed.
    const char *genf =
        "%s[[cccc::comptime]] int rev = %d;\n"
        "[[cccc::comptime]] int unrelated(void) { return %d; }\n"
        "[[cccc::comptime]] void argq(const char *code, const char *c) {\n"
        "  Obj *fn = MakeFunction(\"arg_q\", GetType(\"int\"));\n"
        "  WithFn(fn) { FnSetBody(fn, Quote(code)); }\n"
        "  Obj *g = MakeFunction(\"arg_c\", GetType(\"int\"));\n"
        "  WithFn(g) { FnSetBody(g, MakeReturn(MakeIntLiteral(c[0]))); }\n"
        "  PublishNode(fn);\n"
        "  PublishNode(g);\n"
        "}\n";
    char       args[1024];
    const char *call = "argq(\"return 7;\", \"x\");";
    for (int i = 0; i < 3; i++) {
        snprintf(args, sizeof(args), genf, val42, i > 0, i > 1);
        write_ct(args, "val()", "3", call);
        CHECK(cc_debug_reload(&vm, ct_path) == 0, "arguments after rebuild %d",
              i);
        CHECK(eval("arg_q()") == 7 && eval("arg_c()") == 'x',
              "arguments arrive %d", i);
    }

    // Pointers comptime code stored while running follow the regenerated code.
    char ptr[1024], ptr2[1100];
    snprintf(ptr, sizeof(ptr),
             "%s[[cccc::comptime]] int helper(void) { return 21; }\n"
             "[[cccc::comptime]] Node *viaptr(void) {\n"
             "  static int (*hp)(void);\n"
             "  static struct { int (*fn)(void); } b;\n"
             "  static int (*arr[2])(void);\n"
             "  if (!hp) { hp = helper; b.fn = helper; arr[1] = helper; }\n"
             "  return MakeIntLiteral(hp() + b.fn() + arr[1]());\n"
             "}\n",
             val42);
    const char *pad = "int pad_a(void) { return 1; }\n"
                      "int pad_b(void) { return 2; }\n";
    write_ct(ptr, "viaptr()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "pointer stored by comptime");
    CHECK(eval("f()") == 63, "stored pointers call");
    write_ct(ptr, "viaptr() + 1", "3", pad);
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "regenerated code moved");
    CHECK(eval("f()") == 64, "stored pointers follow a regeneration: %lld",
          eval("f()"));
    snprintf(ptr2, sizeof(ptr2),
             "%s[[cccc::comptime]] int noise(void) { return 0; }\n", ptr);
    write_ct(ptr2, "viaptr() + 2", "3", pad);
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "comptime rebuilt");
    CHECK(eval("f()") == 65, "stored pointers follow a rebuild: %lld",
          eval("f()"));

    char quote[1024];
    snprintf(quote, sizeof(quote),
             "%s[[cccc::comptime]] Node *mkq(void) { return Quote(\"{ int "
             "qv(void) { "
             "return %%d; } }\"); }\n",
             val42);
    char quote5[1024], quote6[1024];
    snprintf(quote5, sizeof(quote5), quote, 5);
    snprintf(quote6, sizeof(quote6), quote, 6);
    write_ct(quote5, "val()", "3", "mkq();");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "spliced call runs");
    CHECK(eval("qv()") == 5, "a spliced function is added");
    write_ct(quote6, "val()", "3", "mkq();");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "spliced call runs again");
    CHECK(eval("qv()") == 6, "a spliced function is redefined");
    write_ct(val42, "val()", "3 +", "");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "parse error refused");
    CHECK(vm.error_count == 0, "diagnostics are cleared");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] Node *bad(void) { return +; }", val42);
    write_ct(both, "val()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "broken comptime refused");
    CHECK(vm.error_count == 0, "diagnostics are cleared");
    CHECK(eval("f()") == 42, "the session is as it was");

    // A builtin's error leaves the paused program as it was.
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] void failt(void) { GetType(\"nope\"); }\n",
             val42);
    write_ct(both, "val()", "3", "failt();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "file-scope GetType error");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] void failv(void) { MakeVarRef(\"nope\"); }\n",
             val42);
    write_ct(both, "val()", "3", "failv();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "file-scope MakeVarRef error");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] Node *faile(void) { GetType(\"nope\"); "
             "return MakeIntLiteral(1); }\n",
             val42);
    write_ct(both, "faile()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "expansion error");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] void faild(void) { GlobalVar(\"d\", "
             "GetType(\"int\")); GlobalVar(\"d\", GetType(\"int\")); }\n",
             val42);
    write_ct(both, "val()", "3", "faild();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "duplicate GlobalVar");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] void failm(void) { MacroErrorAt(NULL, "
             "\"no\"); }\n",
             val42);
    write_ct(both, "val()", "3", "failm();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "MacroErrorAt without a node");
    snprintf(both, sizeof(both),
             "%s[[cccc::comptime]] void failp(void) { PublishNode("
             "MakeFunction(\"pk\", GetType(\"int\"))); "
             "PublishNode(GlobalVar(\"pk\", GetType(\"int\"))); }\n",
             val42);
    write_ct(both, "val()", "3", "failp();");
    CHECK(cc_debug_reload(&vm, ct_path) != 0, "PublishNode conflict");
    CHECK(vm.error_count == 0, "diagnostics are cleared");
    CHECK(eval("f()") == 42, "the session survives builtin errors");

    snprintf(var, sizeof(var),
             "%sint ct_twice_of(int x) { return x * 2; }\n"
             "[[cccc::comptime]] Node *dbl(void) { return "
             "MakeIntLiteral(ct_twice_of(21)); }",
             val42);
    // Last: dbl stays in the comptime program, and the reloads after this
    // one add no comptime code to rebuild it without ct_twice_of.
    write_ct(var, "dbl()", "3", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "comptime calls a file function");
    CHECK(eval("f()") == 42, "the file function's copy runs at comptime");

    write_ct(val42, "val() + 1", "4", "");
    CHECK(cc_debug_reload(&vm, ct_path) == 0, "reload after refusals");
    CHECK(cc_redefine_function(&vm, "int g(void) { return val() + 5; }") == 0,
          "fix after refusals");
    return 0;
}

static void test_comptime(void) {
    ct_path = write_file("ct.c", "");
    write_ct(
        "[[cccc::comptime]] Node *val(void) { return MakeIntLiteral(42); }",
        "val()", "1", "");

    cc_init(&vm, 0);
    vm.collect_errors           = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)ct_hook, 0, 0);

    Token *tok = cc_preprocess(&vm, ct_path);
    CHECK(tok != NULL, "preprocess");
    Obj *prog   = cc_parse(&vm, tok);
    Obj *merged = cc_link_progs(&vm, &prog, 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);

    int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
    CHECK(rc == (42 + 1) + (42 + 5), "program result %d", rc);
    cc_destroy(&vm);
}

// Comptime code a reload adds may name a runtime global of the file, as in a
// build: it reads the comptime program's copy, made from the initializer.
static const char *rg_path;

static void write_rg(int stage, const char *val, const char *f) {
    static const char *const globals[] = {
        "",
        "int ti = 40;\n"
        "[[cccc::comptime]] Node *rti(void) { return MakeIntLiteral(ti + 2); }\n",
        "static int ts = 50;\n"
        "[[cccc::comptime]] Node *rts(void) { return MakeIntLiteral(ts + 2); }\n",
        "_Thread_local int tt = 60;\n"
        "[[cccc::comptime]] Node *rtt(void) { return MakeIntLiteral(tt + 2); }\n",
    };
    char text[2048] = "";
    for (int i = 1; i <= stage; i++)
        strcat(text, globals[i]);
    char rest[512];
    snprintf(rest, sizeof(rest),
             "[[cccc::comptime]] Node *val(void) { return MakeIntLiteral(%s); }\n"
             "int f(void) { return %s; }\n"
             "int reload_hook(void);\n"
             "int main(void) { reload_hook(); return f(); }\n",
             val, f);
    strcat(text, rest);
    write_file("rg.c", text);
}

static long long rg_hook(void) {
    write_rg(1, "1", "rti()");
    CHECK(cc_debug_reload(&vm, rg_path) == 0, "new int global named");
    CHECK(eval("f()") == 42, "comptime reads the int: %lld", eval("f()"));
    CHECK(eval("ti") == 40, "the program has its own int");

    write_rg(2, "1", "rts()");
    CHECK(cc_debug_reload(&vm, rg_path) == 0, "new static global named");
    CHECK(eval("f()") == 52, "comptime reads the static: %lld", eval("f()"));

    write_rg(3, "1", "rtt()");
    CHECK(cc_debug_reload(&vm, rg_path) == 0, "new thread-local named");
    CHECK(eval("f()") == 62, "comptime reads the thread-local: %lld",
          eval("f()"));

    // The program writes its copy; a rebuilt comptime program still starts
    // from the initializer.
    eval("ti = 1");
    write_rg(3, "2", "rti() + val()");
    CHECK(cc_debug_reload(&vm, rg_path) == 0, "rebuild names an older global");
    CHECK(eval("f()") == 44, "comptime keeps its own copy: %lld", eval("f()"));
    CHECK(eval("ti") == 1, "the program keeps its value");
    return 0;
}

static void test_comptime_runtime_globals(void) {
    rg_path = write_file("rg.c", "");
    write_rg(0, "1", "val()");

    cc_init(&vm, 0);
    vm.collect_errors = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)rg_hook, 0, 0);

    Token *tok = cc_preprocess(&vm, rg_path);
    CHECK(tok != NULL, "preprocess");
    Obj *prog   = cc_parse(&vm, tok);
    Obj *merged = cc_link_progs(&vm, &prog, 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);

    int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
    CHECK(rc == 44, "program result %d", rc);
    cc_destroy(&vm);
}

// Comptime globals keep their values between expansions, a function pointer
// held in one follows the regenerated code, and the paused frames below the
// expansion keep their locals.
static const char *state_path;

static long long state_hook(void) {
    CHECK(cc_redefine_function(&vm, "int b(void) { return next(); }") == 0,
          "first fix expands");
    CHECK(cc_redefine_function(&vm, "int b(void) { return next(); }") == 0,
          "second fix expands");
    CHECK(cc_redefine_function(&vm, "int c(void) { return bad(); }") != 0,
          "fix whose expansion fails refused");
    CHECK(cc_redefine_function(&vm, "int c(void) { return viaptr(); }") == 0,
          "fix through a function pointer table expands");
    CHECK(cc_redefine_function(&vm, "int d(void) { return next() +; }") != 0,
          "failed fix refused");
    CHECK(cc_redefine_function(&vm, "int d(void) { return next(") != 0,
          "truncated comptime call refused");
    CHECK(cc_redefine_function(&vm, "int d(void) { return deep(") != 0,
          "truncated call refused");
    CHECK(cc_redefine_function(&vm, "int c(void) { return viaptr(); }") == 0,
          "session survives truncated input");
    return 0;
}

static void test_comptime_state(void) {
    state_path = write_file(
        "state.c",
        "[[cccc::comptime]] Node *next(void) { static int n = 100; "
        "return MakeIntLiteral(n++); }\n"
        "[[cccc::comptime]] Node *one(void) { return MakeIntLiteral(1); }\n"
        "[[cccc::comptime]] Node *bad(void) { return 0; }\n"
        "[[cccc::comptime]] Node *viaptr(void) { static Node *(*t[1])(void) = "
        "{ one }; "
        "return t[0](); }\n"
        "int a(void) { return next(); }\n"
        "int b(void) { return 0; }\n"
        "int c(void) { return 0; }\n"
        "int reload_hook(void);\n"
        "int deep(int x) { int y = x * 2; reload_hook(); return y + x; }\n"
        "int main(void) {\n"
        "  int keep = 7;\n"
        "  int r = deep(5);\n"
        "  return a() + b() + c() + r + keep;\n"
        "}\n");

    cc_init(&vm, 0);
    vm.collect_errors           = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)state_hook, 0, 0);

    Token *tok = cc_preprocess(&vm, state_path);
    CHECK(tok != NULL, "preprocess");
    Obj *prog   = cc_parse(&vm, tok);
    Obj *merged = cc_link_progs(&vm, &prog, 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);

    // a = 100, b = 101 then 102, c = 1, deep(5) = 15, keep = 7.
    int rc = cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL);
    CHECK(rc == 100 + 102 + 1 + 15 + 7, "program result %d", rc);
    cc_destroy(&vm);
}

// File-scope calls that name runtime globals bind them to the running
// program's storage, whether or not the reload rebuilds the comptime program.
static const char *gl_path;

// The names are call arguments, so a reload keeps the comptime program, or
// are written into the generators, so a changed one rebuilds it.
static bool gl_by_arg;

static void write_gl(const char *globals, const char *expr, const char *named,
                     int pad) {
    char calls[1024], text[2048];
    if (gl_by_arg)
        snprintf(calls, sizeof(calls),
                 "[[cccc::comptime]] void gen(const char *code) {\n"
                 "    Obj *fn = MakeFunction(\"get\", GetType(\"int\"));\n"
                 "    WithFn(fn) { FnSetBody(fn, Quote(code)); }\n"
                 "    PublishNode(fn);\n"
                 "}\n"
                 "gen(\"return %s;\");\n"
                 "[[cccc::comptime]] void ref(const char *name) {\n"
                 "    Obj *fn = MakeFunction(\"get_ref\", GetType(\"int\"));\n"
                 "    WithFn(fn) { FnSetBody(fn, "
                 "MakeReturn(MakeVarRef(name))); }\n"
                 "    PublishNode(fn);\n"
                 "}\n"
                 "ref(%s);\n",
                 expr, named);
    else
        snprintf(calls, sizeof(calls),
                 "[[cccc::comptime]] void gen(void) {\n"
                 "    Obj *fn = MakeFunction(\"get\", GetType(\"int\"));\n"
                 "    WithFn(fn) { FnSetBody(fn, Quote(\"return %s;\")); }\n"
                 "    PublishNode(fn);\n"
                 "}\n"
                 "gen();\n"
                 "[[cccc::comptime]] void ref(void) {\n"
                 "    Obj *fn = MakeFunction(\"get_ref\", GetType(\"int\"));\n"
                 "    WithFn(fn) { FnSetBody(fn, "
                 "MakeReturn(MakeVarRef(\"%s\"))); }\n"
                 "    PublishNode(fn);\n"
                 "}\n"
                 "ref();\n",
                 expr, named);
    snprintf(text, sizeof(text),
             "extern int far_v;\n"
             "%s\n"
             "%s"
             "void bump(void) { e += 10; s += 20; }\n"
             "int pad(void) { return %d; }\n"
             "int reload_hook(void);\n"
             "int main(void) { reload_hook(); return 0; }\n",
             globals, calls, pad);
    write_file("gl.c", text);
}

#define GL "int e = 1;\nstatic int s = 2;"
#define GL_ADDED                                                               \
    GL "\nint added = 100;\nstatic int added_s = 1000;\n"                      \
       "constexpr int added_k = 4;\nstatic int added_fn(void) { return 3000; }"

static void reload_gl(const char *globals, const char *expr, const char *named,
                      int pad, long long get, long long ref,
                      const char *what) {
    write_gl(globals, expr, named, pad);
    CHECK(cc_debug_reload(&vm, gl_path) == 0, "%s", what);
    CHECK(eval("get()") == get, "%s: get() is %lld", what, eval("get()"));
    CHECK(eval("get_ref()") == ref, "%s: get_ref() is %lld", what,
          eval("get_ref()"));
}

static long long gl_hook(void) {
    CHECK(cc_repl_eval(&vm, "bump()", NULL) == 0, "bump");
    reload_gl(GL, "e + s + far_v", "s", 1, 38, 22, "nothing renamed");
    reload_gl(GL, "e + s", "e", 1, 33, 11, "other names");
#define SUM "e + added + added_s + added_k + added_fn()"
    reload_gl(GL_ADDED, SUM, "added_s", 1, 4115, 1000,
              "names added with the call");
    reload_gl(GL_ADDED, SUM, "added_s", 2, 4115, 1000, "added names stay");

    write_gl(GL, "e + nosuch", "s", 2);
    CHECK(cc_debug_reload(&vm, gl_path) != 0, "unknown name refused");
    write_gl(GL, "e + other_s", "s", 2);
    CHECK(cc_debug_reload(&vm, gl_path) != 0, "another input's static refused");
    write_gl(GL, "e + s", "other_s", 2);
    CHECK(cc_debug_reload(&vm, gl_path) != 0, "MakeVarRef of it refused");
    reload_gl(GL, "e + s", "s", 2, 33, 22, "reload after refusals");
    reload_gl(GL, "e + s", "s", 3, 33, 22, "second reload after refusals");
    return 0;
}

static void test_file_scope_globals(bool by_arg, bool reloaded_first) {
    gl_by_arg = by_arg;
    gl_path   = write_file("gl.c", "");
    write_gl(GL, "e + s + far_v", "s", 0);
    const char *other =
        write_file("gl_other.c", "int far_v = 5;\n"
                                 "static int other_s;\n"
                                 "int use(void) { return other_s; }\n"
                                 // eval() looks up in the last input's scope
                                 "int get(void);\n"
                                 "int get_ref(void);\n"
                                 "void bump(void);\n");

    cc_init(&vm, 0);
    vm.collect_errors = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)gl_hook, 0, 0);

    // The session's scope is the last input's.
    const char *paths[2] = {other, gl_path};
    if (reloaded_first) {
        paths[0] = gl_path;
        paths[1] = other;
    }
    Token      *toks[2];
    Obj        *progs[3];
    for (int i = 0; i < 2; i++) {
        vm.compiler.comptime.cur_input = i;
        toks[i]               = cc_preprocess(&vm, paths[i]);
        CHECK(toks[i] != NULL, "preprocess %s", paths[i]);
    }
    cc_execute_inline_macros(&vm, toks, 2);
    for (int i = 0; i < 2; i++) {
        if (i)
            cc_leave_top_file_scope(&vm);
        vm.compiler.comptime.parse_seed = cc_preparse_seed(&vm, i);
        vm.compiler.comptime.cur_input  = i;
        progs[i]               = cc_parse(&vm, toks[i]);
    }
    progs[2]    = vm.compiler.comptime.macro_globals;
    Obj *merged = cc_link_progs(&vm, progs, progs[2] ? 3 : 2);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);
    CHECK(cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL) == 0, "program runs");
    cc_destroy(&vm);
}

static bool ff_known;

static long long ff_hook(void) {
    const char *src = "static int val(void) { return K * 10; }";
    int         rc  = cc_debug_fix(&vm, "ff_a.c:val", src);
    if (!ff_known) {
        CHECK(rc != 0, "fix without the function's file is refused");
        CHECK(eval("a_val()") == 2, "nothing changed");
        return 0;
    }
    CHECK(rc == 0, "fix in the first file");
    CHECK(eval("a_val()") == 20, "with that file's macro: %lld", eval("a_val()"));
    CHECK(eval("val()") == 3, "the other file's static stays");
    CHECK(cc_debug_fix(&vm, "ff_b.c:val", src) == 0, "fix in the last file");
    CHECK(eval("val()") == 30 && eval("a_val()") == 20, "only that one");
    CHECK(cc_debug_fix(&vm, "none.c:val", src) != 0, "no such file");
    return 0;
}

// cc_debug_fix(vm, "file:function", source) in a program of two files.
static void test_fix_in_file(bool known) {
    ff_known             = known;
    const char *paths[2] = {
        write_file("ff_a.c", "#define K 2\n"
                             "static int val(void) { return K; }\n"
                             "int a_val(void) { return val(); }\n"),
        write_file("ff_b.c", "#define K 3\n"
                             "static int val(void) { return K; }\n"
                             "int a_val(void);\n"
                             "int reload_hook(void);\n"
                             "int main(void) { reload_hook(); return val() * 0; "
                             "}\n")};
    cc_init(&vm, 0);
    vm.collect_errors = true;
    init_mode_macros(&vm, NULL);
    cc_register_cfunc(&vm, "reload_hook", (void *)ff_hook, 0, 0);
    Token *toks[2];
    Obj   *progs[2];
    for (int i = 0; i < 2; i++) {
        vm.compiler.comptime.cur_input = i;
        toks[i]                        = cc_preprocess(&vm, paths[i]);
        cc_syntax_end_input(&vm, i, toks[i]);
    }
    cc_execute_inline_macros(&vm, toks, 2);
    for (int i = 0; i < 2; i++) {
        if (i)
            cc_leave_top_file_scope(&vm);
        vm.compiler.comptime.cur_input = i;
        progs[i]                       = cc_parse(&vm, toks[i]);
        if (known)
            cc_pass_input_parsed(&vm, i, 2, progs[i]);
    }
    Obj *merged = cc_link_progs(&vm, progs, 2);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);
    CHECK(cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL) == 0, "program runs");
    cc_destroy(&vm);
}

// Reloads rerun a file-scope call that splices a definition, on an unchanged
// comptime program. A build without the call compiles that program after the
// parse, over the live file scope; one with it, before.
static const char *sp_path;
static bool        sp_in_build;

static void write_sp(int value, int times, const char *more) {
    char call[128] = "";
    if (value)
        snprintf(call, sizeof(call),
                 "mkq(\"{ int qv(void) { return %d; } }\");\n"
                 "mkq(\"{ int gq = 1; }\");\n",
                 value);
    char text[768];
    snprintf(text, sizeof(text),
             "[[cccc::comptime]] Node *mkq(const char *code) {\n"
             "    return Quote(code);\n"
             "}\n"
             "[[cccc::comptime]] Node *zero(void) { return MakeIntLiteral(0); }"
             "\n"
             "[[cccc::comptime]] void cp(void) {\n"
             "    CopyNode(Quote(\"{ int t = 1; t++; }\"));\n"
             "}\n"
             "%s%s%s"
             "int reload_hook(void);\n"
             "int main(void) { reload_hook(); return zero(); }\n",
             call, times > 1 ? call : "", more);
    write_file("sp.c", text);
}

// The compiled definition of `name` is external and has no enclosing function.
static bool is_plain_definition(const char *name) {
    for (Obj *o = vm.compiler.globals; o; o = o->next)
        if (o->is_function && obj_fn(o)->body && !strcmp(o->name, name))
            return !o->is_static && !obj_fn(o)->parent_fn;
    return false;
}

static long long sp_hook(void) {
    for (int value = sp_in_build ? 6 : 5; value <= 7; value++) {
        write_sp(value, 1, "");
        CHECK(cc_debug_reload(&vm, sp_path) == 0, "spliced call runs: %d",
              value);
        CHECK(eval("qv()") == value, "a spliced function is redefined: %d",
              value);
        CHECK(is_plain_definition("qv"), "spliced outside any function");
    }
    write_sp(8, 2, "");
    CHECK(cc_debug_reload(&vm, sp_path) != 0, "a second definition is refused");
    CHECK(eval("qv()") == 7, "the spliced function is as it was");
    write_sp(7, 1, "cp();\n");
    CHECK(cc_debug_reload(&vm, sp_path) != 0,
          "copying a local at file scope is refused, as in a build");
    return 0;
}

static void test_spliced_definition(bool in_build) {
    sp_in_build = in_build;
    sp_path     = write_file("sp.c", "");
    write_sp(in_build ? 5 : 0, 1, "");

    cc_init(&vm, 0);
    vm.collect_errors = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)sp_hook, 0, 0);

    Token *tok = cc_preprocess(&vm, sp_path);
    CHECK(tok != NULL, "preprocess");
    cc_execute_inline_macros(&vm, &tok, 1);
    vm.compiler.comptime.parse_seed = cc_preparse_seed(&vm, 0);
    Obj *progs[2]          = {cc_parse(&vm, tok), vm.compiler.comptime.macro_globals};
    Obj *merged = cc_link_progs(&vm, progs, progs[1] ? 2 : 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);
    CHECK(cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL) == 0, "program runs");
    cc_destroy(&vm);
}

static char *write_sx(const char *handler) {
    char text[512];
    snprintf(text, sizeof(text),
             "%s"
             "int sx_get(void) {\n"
             "    return sx_val;\n"
             "}\n",
             handler);
    return write_file("sx.c", text);
}

#define SX_HANDLER(value)                                                      \
    "[[cccc::comptime(syntax(\"sx_val\"))]]\n"                                 \
    "Token *sx_val(TokCursor *c) {\n"                                          \
    "    return `" #value "`;\n"                                               \
    "}\n"

// A reload replaces the file's syntax macros and expands it with them.
static void test_syntax_reload(void) {
    char *p = write_sx(SX_HANDLER(1));
    load(p);
    CHECK(eval("sx_get()") == 1, "loaded");
    write_sx(SX_HANDLER(2));
    CHECK(cc_debug_reload(&vm, p) == 0, "reload with a changed handler");
    CHECK(eval("sx_get()") == 2, "expanded with the new handler");
    write_sx("");
    CHECK(cc_debug_reload(&vm, p) != 0, "a use without its handler is refused");
    CHECK(eval("sx_get() + sx_val") == 4, "the handler is put back");
}

// The session takes a reloaded file's #defines.
static void test_reload_defines(void) {
    char *p = write_file("rd.c", "#define RD 3\nint rd(void) { return RD; }\n");
    load(p);
    CHECK(eval("RD") == 3, "loaded");
    write_file("rd.c", "#define RD 4\nint rd(void) { return RD; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload");
    CHECK(eval("RD * 10 + rd()") == 44, "the new definition");
    write_file("rd.c", "int rd(void) { return RD_GONE; }\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "refused");
    CHECK(eval("RD") == 4, "a refused reload keeps the definition");
    write_file("rd.c", "int rd(void) { return 5; }\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload without the define");
    CHECK(cc_repl_eval(&vm, "RD", NULL) != 0, "the definition is gone");
}

// Comptime code calls later() before its body, which uses a syntax macro, is
// expanded; the body is linked into the comptime program once it is.
static char *write_late(int value, const char *body) {
    char text[1024];
    snprintf(text, sizeof(text),
             "int ext(int);\n"
             "[[cccc::comptime(syntax(\"lf\"))]]\n"
             "Token *lf(TokCursor *c) {\n"
             "    return `%d`;\n"
             "}\n"
             "static int later(void) {\n"
             "%s"
             "}\n"
             "[[cccc::comptime(syntax(\"call_late\"))]]\n"
             "Token *call_late(TokCursor *c) {\n"
             "    return later() == %d ? `42` : `0`;\n"
             "}\n"
             "int use_late(void) {\n"
             "    return call_late;\n"
             "}\n",
             value, body, value);
    return write_file("late.c", text);
}

static void test_syntax_reload_pending(void) {
    char *p = write_late(40, "    return lf;\n");
    load(p);
    CHECK(eval("use_late()") == 42, "loaded");
    write_late(41, "    return lf;\n");
    CHECK(cc_debug_reload(&vm, p) == 0, "reload links the pending body");
    CHECK(eval("use_late() + lf") == 83, "comptime code ran the new body");

    write_late(41, "    return ext(lf);\n");
    CHECK(cc_debug_reload(&vm, p) != 0, "a call with no body is refused");
    write_late(41, "    static int (*p)(int) = ext;\n"
                   "    return p ? lf : 0;\n");
    CHECK(cc_debug_reload(&vm, p) != 0,
          "a static naming a function with no body is refused");
    CHECK(eval("use_late()") == 42, "the session keeps working");
    CHECK(eval("1 + 2") == 3, "and compiles new lines");
}

// A command-line input's handlers are replaced while its program runs.
static char *bx_path;

static void write_bx(int value, bool handler) {
    char text[512];
    snprintf(text, sizeof(text),
             "#define BX_STAMP_%d\n"
             "%s"
             "int bx_get(void) {\n"
             "    return bx_val;\n"
             "}\n"
             "int reload_hook(void);\n"
             "int main(void) {\n"
             "    reload_hook();\n"
             "    return bx_get();\n"
             "}\n",
             value,
             handler ? (value == 1 ? "[[cccc::comptime(syntax(\"bx_val\"))]]\n"
                                     "Token *bx_val(TokCursor *c) { return `1`; }\n"
                                   : "[[cccc::comptime(syntax(\"bx_val\"))]]\n"
                                     "Token *bx_val(TokCursor *c) { return `2`; }\n")
                     : "");
    write_file("bx.c", text);
}

// The macros debugger expressions in bx_get see carry `stamp`.
static bool bx_stamped(int stamp) {
    Obj *fn = NULL;
    for (Obj *o = vm.compiler.globals; o && !fn; o = o->next)
        if (o->is_function && obj_fn(o)->body && !strcmp(o->name, "bx_get"))
            fn = o;
    HashMap *table = cc_fn_input_macros(&vm, fn);
    char     name[32];
    snprintf(name, sizeof(name), "BX_STAMP_%d", stamp);
    return table && hashmap_get(table, name) &&
           !hashmap_get(table, stamp == 1 ? "BX_STAMP_2" : "BX_STAMP_1");
}

static long long bx_hook(void) {
    CHECK(bx_stamped(1), "the file's macros");
    write_bx(2, true);
    CHECK(cc_debug_reload(&vm, bx_path) == 0, "reload with a changed handler");
    CHECK(eval("bx_get()") == 2, "expanded with the new handler");
    CHECK(bx_stamped(2), "the reloaded file's macros");
    write_bx(3, false);
    CHECK(cc_debug_reload(&vm, bx_path) != 0,
          "a use without its handler is refused");
    CHECK(eval("bx_get()") == 2, "the reloaded definition stays");
    CHECK(bx_stamped(2), "a refused reload keeps the macros");
    return 0;
}

static void test_syntax_reload_build(void) {
    bx_path = path_of("bx.c");
    write_bx(1, true);

    cc_init(&vm, 0);
    vm.collect_errors = true;
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_register_cfunc(&vm, "reload_hook", (void *)bx_hook, 0, 0);

    Token *tok = cc_preprocess(&vm, bx_path);
    CHECK(tok != NULL, "preprocess");
    cc_syntax_end_input(&vm, 0, tok);
    cc_execute_inline_macros(&vm, &tok, 1);
    vm.compiler.comptime.parse_seed = cc_preparse_seed(&vm, 0);
    Obj *progs[2]          = {cc_parse(&vm, tok), vm.compiler.comptime.macro_globals};
    Obj *merged = cc_link_progs(&vm, progs, progs[1] ? 2 : 1);
    cc_expand_macros(&vm, merged);
    cc_compile(&vm, merged);
    CHECK(cc_run_at(&vm, (Pc)vm.text_seg[0], 0, NULL) == 2,
          "the program calls the reloaded function");
    cc_destroy(&vm);
}

int main(void) {
    snprintf(dir, sizeof(dir), "%s/cccc-reload-XXXXXX",
             getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    if (!mkdtemp(dir)) {
        fprintf(stderr, "FAIL: mkdtemp\n");
        return 1;
    }
    cc_init(&vm, CCCC_ENABLE_DEBUGGER);
    init_mode_macros(&vm, NULL);
    register_stdlib_functions(&vm);
    cc_repl_init(&vm);

    test_changed_and_kept();
    test_undefined();
    test_reload_adds_initializer();
    test_reload_adds_storage();
    test_reload_sizes_array();
    test_reload_keeps_file_names();
    test_refused_parse_keeps_weak();
    test_refused_attr_handler_keeps_draining();
    test_reload_keeps_thread_local_static();
    test_reload_defines_extern();
    test_refusals();
    test_syntax_reload();
    test_syntax_reload_pending();
    test_reload_defines();
    cc_destroy(&vm);
    test_running_program();
    test_running_program_thread_local();
    test_parked_thread_during_comptime();
    test_failed_comptime_abandons_threads();
    test_teardown_orphans_sleeping_thread();
    test_comptime();
    test_comptime_runtime_globals();
    test_comptime_state();
    test_spliced_definition(false);
    test_spliced_definition(true);
    test_syntax_reload_build();
    for (int i = 0; i < 4; i++)
        test_file_scope_globals(i & 1, i & 2);
    test_fix_in_file(true);
    test_fix_in_file(false);

    if (!failed)
        printf("PASS: debugger reload\n");
    return failed;
}
