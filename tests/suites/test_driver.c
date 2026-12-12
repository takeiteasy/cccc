// CCCC_FLAGS: --testing --comptime-allow=fs,process
// Comptime code compiles and runs other programs through <cccc/driver.h>.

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

[[cccc::comptime]]
Node *native_build(void) {
    char  path[L_tmpnam];
    Unit *u = UnitNew();
    UnitAddSourceText(u, "native.c", "int main(void) { return 11; }");
    Program *p = UnitCompile(u);
    UnitFree(u);
    int rc = p ? RunNative(p, tmpnam(path)) : -100;
    ProgramFree(p);
    if (rc == 0) {
        const char *argv[1];
        argv[0] = path;
        rc      = Spawn(argv, 1, NULL);
    }
    remove(path);
    return MakeIntLiteral(rc);
}

static const int returned = status_return(), exited = status_exit(),
                 aborted = status_abort(), atexit_ran = status_atexit(),
                 args_seen = status_args(), not_compiled = status_compile_error(),
                 once = runs_once(), defined = defines_and_includes(),
                 passed = pass_from_source(),
                 crashed = isolated_crash(), timed_out = isolated_timeout(),
                 captured = isolated_capture(), spawned = spawn_status(),
                 native = native_build();

[[cccc::test]]
void run_vm_returns_the_status(void) {
    AssertEq(returned, 7);
    AssertEq(exited, 9);
    AssertEq(aborted, 134);
    AssertEq(args_seen, 5);
}

[[cccc::test]]
void exit_runs_atexit_handlers(void) {
    AssertEq(atexit_ran, 6);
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
