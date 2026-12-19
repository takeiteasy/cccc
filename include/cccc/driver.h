/*!
 * @file driver.h
 * @brief Compile and run other programs from comptime code.
 *
 * A Unit collects sources and options; UnitCompile turns it into a Program,
 * which runs in a VM of its own (RunVM) or is built by the host compiler
 * (RunNative). Spawn runs a host command.
 *
 * @code
 * #include <cccc/driver.h>
 *
 * [[cccc::comptime]]
 * int child_status(void) {
 *     Unit *u = UnitNew();
 *     UnitAddSourceText(u, "child.c", "int main(void) { return 7; }");
 *     Program *p = UnitCompile(u);
 *     UnitFree(u);
 *     int rc = p ? RunVM(p, NULL) : -1;
 *     ProgramFree(p);
 *     return rc;
 * }
 * @endcode
 *
 * Compiling reads files (the `fs` capability); running a program, building
 * one natively or spawning a command needs `process`.
 */

#pragma once

#ifdef __CCCC__
#pragma cccc comptime
#endif

#include <stdbool.h>

#ifndef __CCCC_TAG
#define __CCCC_TAG(n) __cccc_##n
#endif

typedef struct __CCCC_TAG(Unit) Unit;
typedef struct __CCCC_TAG(Program) Program;

/*! @brief How RunVM, RunNative and Spawn run; NULL means all defaults. */
typedef struct RunOptions {
    int          argc;        /*!< Arguments after the program name. */
    const char **argv;
    bool         isolate;     /*!< RunVM: run in a forked child. */
    int          timeout_ms;  /*!< With isolate, RunNative or Spawn: kill after
                                   this; 0 waits. */
    const char  *stdout_path; /*!< With isolate, RunNative or Spawn: write
                                   stdout here. */
    const char  *stderr_path; /*!< With isolate, RunNative or Spawn: write
                                   stderr here. */
} RunOptions;

/*! @brief A new, empty unit. */
Unit *__builtin_unit_new(void);
/*! @brief Adds a source file; each source is its own translation unit. */
void __builtin_unit_add_source(Unit *u, const char *path);
/*! @brief Adds a source held in a string, under the file name `name`. */
void __builtin_unit_add_source_text(Unit *u, const char *name,
                                    const char *text);
/*! @brief Adds a file whose comptime code registers passes (RegisterPass) on
 *  the unit. It is compiled with the unit. */
void __builtin_unit_add_pass_source(Unit *u, const char *path);
/*! @brief `-I dir`. */
void __builtin_unit_include(Unit *u, const char *dir);
/*! @brief `-D name=value`; a NULL value defines it as 1. */
void __builtin_unit_define(Unit *u, const char *name, const char *value);
/*! @brief Compiles the unit for RunNative only: it may use types the VM
 *  cannot run (_Decimal, _BitInt wider than 128), and RunVM refuses it. */
void __builtin_unit_native(Unit *u);
/*! @brief Applies one command-line word to the unit's VM, such as "-2" or
 *  "--safety=bounds". A bad word is a compile error; an option that widens
 *  what runs needs --comptime-allow=process. */
void __builtin_unit_option(Unit *u, const char *opt);
/*! @brief Compiles the unit; NULL after printing its diagnostics. */
Program *__builtin_unit_compile(Unit *u);
/*! @brief Frees a unit; the programs it compiled stay valid. */
void __builtin_unit_free(Unit *u);

/*! @brief Runs `main`, once per program: its status, the status passed to
 *  exit, 134 for abort, 128 + N for signal N, or -1 when it cannot run (a
 *  second run, or a UnitNative program). */
int __builtin_run_vm(Program *p, const RunOptions *o);
/*! @brief Lowers the compiled program to C and builds an executable at `out`
 *  with the host compiler: 0 on success. Comptime code is not run again.
 *  With options, the build runs in a forked child that honours them. */
int __builtin_run_native(Program *p, const char *out, const RunOptions *o);
/*! @brief Runs a host command, `argv[0]` searched in PATH: its exit status,
 *  128 + N when signal N ends it, or -1 when it cannot start. */
int __builtin_spawn(const char **argv, int argc, const RunOptions *o);
/*! @brief Frees a program. */
void __builtin_program_free(Program *p);

#define UnitNew()                        __builtin_unit_new()
#define UnitAddSource(u, path)           __builtin_unit_add_source(u, path)
#define UnitAddSourceText(u, name, text) __builtin_unit_add_source_text(u, name, text)
#define UnitAddPassSource(u, path)       __builtin_unit_add_pass_source(u, path)
#define UnitInclude(u, dir)              __builtin_unit_include(u, dir)
#define UnitDefine(u, name, value)       __builtin_unit_define(u, name, value)
#define UnitNative(u)                    __builtin_unit_native(u)
#define UnitOption(u, opt)               __builtin_unit_option(u, opt)
#define UnitCompile(u)                   __builtin_unit_compile(u)
#define UnitFree(u)                      __builtin_unit_free(u)
#define RunVM(p, o)                      __builtin_run_vm(p, o)
#define RunNative(p, out, o)             __builtin_run_native(p, out, o)
#define Spawn(argv, argc, o)             __builtin_spawn(argv, argc, o)
#define ProgramFree(p)                   __builtin_program_free(p)
