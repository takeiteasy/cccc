// CCCC_FLAGS: --testing --comptime-allow=fs,process
// Comptime code compiles and runs other programs through <cccc/driver.h>.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <cccc/driver.h>
#pragma cccc comptime include <stdio.h>
#pragma cccc comptime include <string.h>

// A program's status, run once; -100 when it does not compile.
[[cccc::comptime]]
int run_text(const char *src, const RunOptions *o) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c", src);
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunVM(p, o) : -100;
    ProgramFree(p);
    return rc;
}

[[cccc::comptime]]
int run_isolated(const char *src, int timeout_ms) {
    RunOptions o = {0};
    o.isolate    = true;
    o.timeout_ms = timeout_ms;
    return run_text(src, &o);
}

[[cccc::comptime]]
Node *status_return(void) {
    return MakeIntLiteral(run_text("int main(void) { return 7; }", NULL));
}

[[cccc::comptime]]
Node *status_exit(void) {
    return MakeIntLiteral(run_text("#include <stdlib.h>\n"
                                   "int main(void) { exit(9); }",
                                   NULL));
}

[[cccc::comptime]]
Node *status_abort(void) {
    return MakeIntLiteral(run_text("#include <stdlib.h>\n"
                                   "int main(void) { abort(); }",
                                   NULL));
}

// A runtime error in a thread or a callback ends the run, not the compile.
[[cccc::comptime]]
Node *status_faults(void) {
    int rc = run_text("#include <threads.h>\n"
                      "static int work(void *p) { __builtin_trap(); }\n"
                      "int main(void) { thrd_t t; thrd_create(&t, work, 0);"
                      " thrd_join(t, 0); return 7; }",
                      NULL);
    if (rc == -1)
        rc = run_text("#include <stdlib.h>\n"
                      "static int c(const void *a, const void *b)"
                      " { __builtin_trap(); }\n"
                      "int main(void) { int v[2] = {2, 1};"
                      " qsort(v, 2, 4, c); return 7; }",
                      NULL);
    return MakeIntLiteral(rc);
}

// atexit handlers run before exit ends the run.
[[cccc::comptime]]
Node *status_atexit(void) {
    return MakeIntLiteral(run_text("#include <stdlib.h>\n"
                                   "static int code = 1;\n"
                                   "static void bye(void) { _Exit(code); }\n"
                                   "int main(void) { code = 6; atexit(bye);"
                                   " exit(2); }",
                                   NULL));
}

[[cccc::comptime]]
Node *status_args(void) {
    const char *args[2];
    args[0]     = "one";
    args[1]     = "two";
    RunOptions o = {0};
    o.argc       = 2;
    o.argv       = args;
    return MakeIntLiteral(run_text("#include <string.h>\n"
                                   "int main(int argc, char **argv) {\n"
                                   "    return argc == 3 && !strcmp(argv[2],"
                                   " \"two\") ? 5 : 1;\n"
                                   "}",
                                   &o));
}

[[cccc::comptime]]
Node *status_compile_error(void) {
    return MakeIntLiteral(run_text("int main(void) { return 0 }", NULL));
}

[[cccc::comptime]]
Node *runs_once(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c", "int main(void) { return 3; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int first  = RunVM(p, NULL);
    int second = RunVM(p, NULL);
    ProgramFree(p);
    return MakeIntLiteral(first == 3 && second == -1);
}

[[cccc::comptime]]
Node *defines_and_includes(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c",
                      "int main(void) { return VALUE + OTHER; }");
    UnitDefine(u, "VALUE", "40");
    UnitDefine(u, "OTHER", NULL);
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunVM(p, NULL) : -100;
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

// The pass file registers on the unit and rewrites the program's main.
[[cccc::comptime]]
Node *pass_from_source(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c", "int main(void) { return 1; }");
    UnitAddPassSource(u, "tests/suites/driver_pass_input.c");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunVM(p, NULL) : -100;
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

[[cccc::comptime]]
Node *isolated_crash(void) {
    return MakeIntLiteral(
        run_isolated("int main(void) { *(volatile int *)16 = 1; return 0; }",
                     0));
}

[[cccc::comptime]]
Node *isolated_timeout(void) {
    return MakeIntLiteral(run_isolated("int main(void) { for (;;) ; }", 200));
}

[[cccc::comptime]]
Node *isolated_capture(void) {
    char       path[L_tmpnam];
    RunOptions o  = {0};
    o.isolate     = true;
    o.stdout_path = tmpnam(path);
    int  rc       = run_text("#include <stdio.h>\n"
                             "int main(void) { puts(\"captured\"); return 4; }",
                             &o);
    char buf[32]  = {0};
    FILE *f       = fopen(path, "r");
    if (f) {
        fgets(buf, sizeof buf, f);
        fclose(f);
    }
    remove(path);
    return MakeIntLiteral(rc == 4 && !strcmp(buf, "captured\n"));
}

[[cccc::comptime]]
Node *spawn_status(void) {
    const char *argv[3];
    argv[0] = "sh";
    argv[1] = "-c";
    argv[2] = "exit 4";
    return MakeIntLiteral(Spawn(argv, 3, NULL));
}

// Builds `p` with the host compiler and runs it: its status, or -100 when
// there is no program and -101 when the build fails.
[[cccc::comptime]]
int native_status(Program *p) {
    char path[L_tmpnam];
    if (!p)
        return -100;
    if (RunNative(p, tmpnam(path), NULL) != 0)
        return -101;
    const char *argv[1];
    argv[0] = path;
    int rc  = Spawn(argv, 1, NULL);
    remove(path);
    return rc;
}

[[cccc::comptime]]
Node *native_build(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "native.c", "int main(void) { return 11; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = native_status(p);
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

// A failed host build is a status, its output goes where the options say,
// and the compile goes on.
[[cccc::comptime]]
Node *native_build_fails(void) {
    char       errors[L_tmpnam];
    RunOptions o  = {0};
    o.stderr_path = tmpnam(errors);
    Unit *u       = UnitNew();
    UnitAddSourceText(u, "native.c", "int main(void) { return 0; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunNative(p, "/nonexistent-cccc-dir/out", &o) : -100;
    ProgramFree(p);
    FILE *f        = fopen(errors, "r");
    bool  reported = f && fgetc(f) != EOF;
    if (f)
        fclose(f);
    remove(errors);
    return MakeIntLiteral(rc != 0 && rc != -100 && reported);
}

// A unit that compiles but cannot be lowered: RunNative in this process
// reports it and returns.
[[cccc::comptime]]
Node *native_lowering_fails(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "cleanup.c",
                      "static void rel(int *p) { (void)p; }\n"
                      "int main(void) {\n"
                      "    __block int x __attribute__((cleanup(rel))) = 0;\n"
                      "    return x;\n"
                      "}\n");
    Program *p = UnitCompile(u);
    UnitFree(u);
    char path[L_tmpnam];
    int  rc = p ? RunNative(p, tmpnam(path), NULL) : -100;
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

[[cccc::comptime]]
Node *native_pass(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c", "int main(void) { return 1; }");
    UnitAddPassSource(u, "tests/suites/driver_pass_input.c");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = native_status(p);
    ProgramFree(p);
    return MakeIntLiteral(rc);
}

// The source changes after the compile; the build follows the compile.
[[cccc::comptime]]
Node *native_from_compiled(void) {
    char  path[L_tmpnam + 2];
    FILE *f;
    snprintf(path, sizeof path, "%s.c", tmpnam(NULL));
    f = fopen(path, "w");
    fputs("int main(void) { return 3; }\n", f);
    fclose(f);
    Unit *u = UnitNew();
    UnitAddSource(u, path);
    Program *p = UnitCompile(u);
    UnitFree(u);
    f = fopen(path, "w");
    fputs("int main(void) { return 2; }\n", f);
    fclose(f);
    int rc = native_status(p);
    ProgramFree(p);
    remove(path);
    return MakeIntLiteral(rc);
}

[[cccc::comptime]]
Node *native_after_vm(void) {
    Unit *u = UnitNew();
    UnitAddSourceText(u, "child.c",
                      "int n = 2; int main(void) { return n += 3; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int vm_rc  = p ? RunVM(p, NULL) : -100;
    int nat_rc = native_status(p);
    ProgramFree(p);
    return MakeIntLiteral(vm_rc * 100 + nat_rc);
}

// A native unit may use a type the VM cannot run, and RunVM refuses it.
[[cccc::comptime]]
Node *native_only_type(void) {
    Unit *u = UnitNew();
    UnitNative(u);
    UnitAddSourceText(u, "wide.c",
                      "int main(void) {\n"
                      "    unsigned _BitInt(200) x = 1;\n"
                      "    x <<= 150;\n"
                      "    return (int)(x >> 148);\n"
                      "}\n");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int vm_rc  = p ? RunVM(p, NULL) : -100;
    int nat_rc = native_status(p);
    ProgramFree(p);
    return MakeIntLiteral(vm_rc * 100 + nat_rc);
}

// Safety options reach the unit's VM; without one the overrun goes unseen.
[[cccc::comptime]]
int oob_status(const char *opt) {
    Unit *u = UnitNew();
    if (opt)
        UnitOption(u, opt);
    UnitAddSourceText(u, "child.c",
                      "int main(void) {\n"
                      "    int a[4] = {0};\n"
                      "    volatile int i = 6;\n"
                      "    a[i] = 1;\n"
                      "    return 7;\n"
                      "}\n");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunVM(p, NULL) : -100;
    ProgramFree(p);
    return rc;
}

[[cccc::comptime]]
Node *unit_option_safety(void) {
    bool plain_ok = oob_status(0) == 7;
    bool level    = oob_status("-2") != 7;
    bool named    = oob_status("--safety=bounds") != 7;
    return MakeIntLiteral(plain_ok && level && named);
}

static const int detected = unit_option_safety();

static const int returned = status_return(), exited = status_exit(),
                 aborted = status_abort(), atexit_ran = status_atexit(),
                 faulted = status_faults(),
                 args_seen = status_args(), not_compiled = status_compile_error(),
                 once = runs_once(), defined = defines_and_includes(),
                 passed = pass_from_source(),
                 crashed = isolated_crash(), timed_out = isolated_timeout(),
                 captured = isolated_capture(), spawned = spawn_status(),
                 native = native_build(), native_passed = native_pass(),
                 native_compiled = native_from_compiled(),
                 native_vm = native_after_vm(), native_wide = native_only_type(),
                 native_failed = native_build_fails(),
                 lowering_failed = native_lowering_fails();

[[cccc::test]]
void run_vm_returns_the_status(void) {
    AssertEq(returned, 7);
    AssertEq(exited, 9);
    AssertEq(aborted, 134);
    AssertEq(args_seen, 5);
}

[[cccc::test]]
void unit_option_enables_safety_detectors(void) {
    AssertEq(detected, 1);
}

[[cccc::test]]
void exit_runs_atexit_handlers(void) {
    AssertEq(atexit_ran, 6);
    AssertEq(faulted, -1);
}

[[cccc::test]]
void a_program_that_fails_to_compile_is_null(void) {
    AssertEq(not_compiled, -100);
}

[[cccc::test]]
void a_program_runs_once(void) {
    AssertEq(once, 1);
}

[[cccc::test]]
void unit_defines_reach_the_program(void) {
    AssertEq(defined, 41);
}

[[cccc::test]]
void a_pass_source_rewrites_the_unit(void) {
    AssertEq(passed, 42);
}

[[cccc::test]]
void isolated_runs_report_signals_and_timeouts(void) {
    AssertEq(crashed, 139);
    AssertEq(timed_out, 137);
    AssertEq(captured, 1);
}

[[cccc::test]]
void spawn_and_native_builds(void) {
    AssertEq(spawned, 4);
    AssertEq(native, 11);
}

[[cccc::test]]
void run_native_builds_the_compiled_program(void) {
    AssertEq(native_passed, 42);
    AssertEq(native_compiled, 3);
    AssertEq(native_vm, 505);
    AssertEq(native_failed, 1);
    AssertEq(lowering_failed, 1);
}

[[cccc::test]]
void a_native_unit_builds_but_does_not_run_in_the_vm(void) {
    AssertEq(native_wide, -1 * 100 + 4); // RunVM -1, native 4
}
