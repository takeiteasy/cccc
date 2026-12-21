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

#include "help.h"

#include <stdio.h>
#include <string.h>

// One bit per command, in the order of main.c's Subcommand enum.
#define BARE  (1u << 0)
#define RUN   (1u << 1)
#define DEBUG (1u << 2)
#define BUILD (1u << 3)
#define REPL  (1u << 4)
#define ALL   (BARE | RUN | DEBUG | BUILD | REPL)
#define VM    (BARE | RUN | DEBUG | REPL)
#define TEST  (BARE | RUN | DEBUG | BUILD)

enum { WRAP = 78, FLAG_MAX = 30 };

typedef struct {
    const char *flags;
    const char *text;
    unsigned    cmds;
} Row;

typedef struct {
    const char *title;
    const Row  *rows;
    int         count;
} Section;

#define ROWS(...) (const Row[]){__VA_ARGS__}
#define SECTION(title, ...)                                                    \
    {title, ROWS(__VA_ARGS__), sizeof ROWS(__VA_ARGS__) / sizeof(Row)}

static const Section sections[] = {
    SECTION("Options",
            {"-h, --help", "Show this message", ALL},
            {"--version", "Print the version, host triple and features", ALL},
            {"-I, --include-path DIR", "Add DIR to the include path", ALL},
            {"-L, --library-path DIR", "Add DIR to the library search path",
             ALL},
            {"-l, --library NAME", "Link a dynamic library by name or path",
             ALL},
            {"-D, --define NAME[=VAL]", "Define a macro", ALL},
            {"-U, --undef NAME", "Undefine a macro", ALL},
            {"--std=STD",
             "C standard: c89, c99, c11, c17, c23 or a gnu variant "
             "(default gnu23)",
             ALL},
            {"-fms-extensions", "A tagged struct with no member name is a member",
             ALL},
            {"--prelude HEADER",
             "#include \"HEADER\" ahead of each input (also -include)", ALL},
            {"--prelude-std HEADER", "#include <HEADER> ahead of each input",
             ALL},
            {"--plugin NAME|FILE", "Load a comptime add-on", ALL},
            {"--plugin-opt K=V", "A value for the add-on's PluginOption(\"K\")",
             ALL},
            {"-fno-comptime", "Skip the comptime phase", ALL},
            {"-ffreestanding", "No library functions for the program (-l still links); not with --testing", ALL},
            {"-fno-preprocess", "Skip the preprocessor", ALL},
            {"-fasm-passthru",
             "Compile asm(\"...\") with the host compiler and call it over FFI",
             ALL},
            {"-j, --json", "Diagnostics and dumps as JSON", ALL},
            {"-v, --verbose", "Debug logging", ALL},
            {"-e, --entry NAME", "Entry-point function (default main)",
             RUN | DEBUG | BARE}),

    SECTION("Compile",
            {"-o, --out FILE", "Output file (default ./a.out)", BARE},
            {"-c, --compile", "Write an object file and do not link", BARE},
            {"-S, --assembly", "Write host assembly", BARE},
            {"--emit=KIND",
             "Write to stdout instead: preprocessed, expanded, tokens, ast or "
             "decls; lowered writes lowered C to -o (default ./a.gen.c)",
             BARE},
            {"--deps-file=PATH",
             "Write a make-style dependency rule for a compile or "
             "--emit=expanded/lowered",
             BARE},
            {"--test-run[=LEVEL]",
             "Run the program under the VM first (none, basic, standard or "
             "max, or 0-3); compile only if it runs clean",
             BARE},
            {"-- WORDS",
             "Words after -- go last on the host cc line (-O2, -g, -s, "
             "-framework X, an object)",
             BARE}),

    SECTION("Run",
            {"-d, --disassemble", "Disassemble the compiled bytecode", RUN | DEBUG},
            {"--debug", "Start the interactive debugger", RUN},
            {"--vm-profile", "Count executed opcodes and print a report",
             RUN | DEBUG | BARE},
            {"--no-debug-on-crash", "Do not drop into the debugger on a crash",
             RUN | DEBUG | BARE},
            {"-- ARGS", "Arguments for the program", RUN | DEBUG}),

    SECTION("Test (--testing)",
            {"-t, --testing",
             "Run the [[cccc::test]] functions; with a compile, run or build, "
             "run them first and stop if one fails",
             TEST},
            {"--native",
             "Build the test harness with CCCC_NATIVE_CC and run the binary; "
             "words after -- go to the host cc",
             TEST},
            {"--test=GLOB", "Run only tests whose name matches GLOB", TEST},
            {"--test-suite=NAME",
             "Run NAME and its sub-suites (a glob switches to fnmatch)", TEST},
            {"--list-tests", "List test names without running", TEST},
            {"--fail-fast", "Stop after the first failing test", TEST},
            {"--test-timeout=N",
             "Per-test timeout in seconds, 0 for none (a test's timeout = ms "
             "overrides it)",
             TEST},
            {"--test-format=FMT", "Result format: tap (default), plain or json",
             TEST}),

    SECTION("Build (words after the build file; see docs/build.md)",
            {"NAME...", "Build only the named targets", BUILD},
            {"-jN, -k, -n, -q, -v", "Jobs, keep going, dry run, quiet, verbose",
             BUILD},
            {"--list", "List the @build factories and exit", BUILD},
            {"--out-dir=PATH", "Where build output goes (default build)", BUILD},
            {"--cache[=PATH]", "Keep a content-addressed object cache", BUILD},
            {"--profile=NAME", "Build profile", BUILD},
            {"--triple=T, --cc=CC", "Target triple, host compiler", BUILD},
            {"--tool-allow=N", "Allow an external tool", BUILD},
            {"--opt=K=V", "A value for the script's BuildOption", BUILD},
            {"--install", "Run the install step", BUILD},
            {"-- ARGS", "Arguments for the build entry (BuildArgv)", BUILD}),

    SECTION("Watch",
            {"--watch", "Hot-reload the program on a save; rebuild under build; "
                        "reload :load files in the REPL",
             RUN | DEBUG | BUILD | REPL},
            {"--watch-path=PATH", "Also watch a file or directory (repeatable)",
             RUN | DEBUG | BUILD | REPL},
            {"--watch-ignore=GLOB", "Ignore matching paths (repeatable)",
             RUN | DEBUG | BUILD | REPL},
            {"--watch-debounce=MS", "Quiet time that ends a burst of saves "
                                    "(default 100)",
             RUN | DEBUG | BUILD | REPL},
            {"--watch-clear", "Clear the terminal before each restart",
             RUN | DEBUG | BUILD | REPL},
            {"--watch-restart", "Restart instead of reloading",
             RUN | DEBUG | BUILD | REPL}),

    SECTION("Warnings",
            {"-Wall, -Wextra", "Common and extra warning categories", ALL},
            {"-W<name>, -Wno-<name>", "Enable or disable one category", ALL},
            {"-w, --no-warnings", "Silence every warning", ALL},
            {"--list-warnings", "Print the -W names, one per line", ALL},
            {"--Werror", "Treat enabled warnings as errors", ALL},
            {"-Werror=<name>", "Promote one category", ALL},
            {"-Wno-error=<name>", "Do not promote one category", ALL},
            {"-n, --max-errors=N", "Cap diagnostics at N (default 20)", ALL}),

    SECTION("Preprocessor",
            {"--embed-limit=SIZE", "#embed size warning limit (default 10MB)",
             ALL},
            {"--embed-hard-limit", "Make that limit an error", ALL},
            {"--macro-recursion-limit=N",
             "Comptime macro recursion depth (default 256, 0 unlimited)", ALL}),

    SECTION("Safety (run, debug, --testing)",
            {"-0 .. -3", "Safety level: none, basic, standard, max", VM},
            {"--safety=LIST",
             "Detectors added to the level, -NAME removes one (docs/safety.md)",
             VM},
            {"-fno-vm-heap", "Use the host allocator, not the VM heap", VM},
            {"-fthread-safety", "Race and lock-order diagnostics", VM},
            {"-ftrap-fp-divzero", "Abort on float division by zero", VM}),

    SECTION("FFI and capabilities",
            {"--ffi-allow=LIST", "Allow only these native functions", VM},
            {"--ffi-deny=LIST", "Deny these native functions", VM},
            {"-fno-ffi", "Block every native call", VM},
            {"--ffi-errors-fatal", "Abort on an FFI policy violation", VM},
            {"--ffi-type-checking", "Check registered FFI call arity", VM},
            {"--comptime-allow=LIST",
             "Grant comptime fs, process, dlopen, thread or all", ALL},
            {"--sandbox",
             "Confine the process: no network, writes to output and temp only",
             ALL},
            {"--sandbox-read PATH", "Let --sandbox read PATH too", ALL},
            {"--sandbox-exec PATH", "Let --sandbox run PATH too", ALL}),

#ifdef CCCC_HAS_CURL
    SECTION("URL includes",
            {"--allow-url", "Download uncached #include/#embed <https://...>",
             ALL},
            {"--url-cache-dir DIR", "Directory for cached fetches", ALL},
            {"--url-cache-clear", "Clear the cache and exit", ALL},
            {"--url-timeout=SECONDS", "Fetch timeout (default 30)", ALL},
            {"--url-max-size=SIZE", "Largest fetched payload (default 10MB)",
             ALL}),
#endif

    SECTION("Configuration (docs/config.md)",
            {"--no-config", "Ignore config.toml and .cccc.toml", ALL},
            {"--show-config", "Print the config files read and what they add",
             ALL},
            {"--trust[=PATH]", "Approve a project .cccc.toml's grants", ALL},
            {"--untrust[=PATH]", "Withdraw that approval", ALL},
            {"--trust-hash[=on|off]", "With --trust: pin the file by SHA-256",
             ALL}),
};

static const struct {
    const char *name;
    const char *summary;
    const char *usage;
} commands[] = {
    {"(none)", "Build a native executable (./a.out, or -o)",
     "[options] file... [-- cc-args]"},
    {"run", "Run main() in the VM", "run [options] file... [-- args]"},
    {"debug", "Run main() under the interactive debugger",
     "debug [options] file... [-- args]"},
    {"build", "Run a build script",
     "build [options] file [targets] [build options]"},
    {"repl", "Start an interactive read-eval-print loop", "repl [options]"},
    // Help only: it parses as a bare invocation.
    {"compile", "Build a native executable; --testing tests first",
     "compile [options] file... [-- cc-args]"},
};

// Prints `text` wrapped at WRAP, continuation lines indented by `indent`.
static void print_wrapped(const char *text, int indent, int col) {
    while (*text) {
        int len = (int)strlen(text);
        int fit = WRAP - col;
        if (len > fit) {
            int cut = fit;
            while (cut > 0 && text[cut] != ' ')
                cut--;
            len = cut > 0 ? cut : fit;
        }
        printf("%.*s\n", len, text);
        text += len;
        while (*text == ' ')
            text++;
        if (*text) {
            printf("%*s", indent, "");
            col = indent;
        }
    }
}

static void print_section(const Section *sec, unsigned bit) {
    int width = 0, shown = 0;
    for (int i = 0; i < sec->count; i++) {
        if (!(sec->rows[i].cmds & bit))
            continue;
        int n = (int)strlen(sec->rows[i].flags);
        if (n <= FLAG_MAX && n > width)
            width = n;
        shown++;
    }
    if (!shown)
        return;
    printf("\n%s:\n", sec->title);
    for (int i = 0; i < sec->count; i++) {
        const Row *r = &sec->rows[i];
        if (!(r->cmds & bit))
            continue;
        int indent = 2 + width + 2;
        if ((int)strlen(r->flags) > FLAG_MAX) {
            printf("  %s\n%*s", r->flags, indent, "");
            print_wrapped(r->text, indent, indent);
        } else {
            printf("  %-*s  ", width, r->flags);
            print_wrapped(r->text, indent, indent);
        }
    }
}

void cccc_print_help(const char *argv0, int sub) {
    unsigned bit = 1u << sub;
    printf("CCCC: Comprehensive C Compensation Compiler\n"
           "https://github.com/takeiteasy/cccc\n\n");
    printf("Usage: %s %s\n", argv0, commands[sub].usage);
    if (sub == 0) {
        printf("\nA bare invocation is a cc drop-in: it builds a native "
               "executable; --testing alone runs the tests, 'compile --testing' tests "
               "and then builds.\n\nCommands:\n");
        for (int i = 1; i < (int)(sizeof commands / sizeof *commands); i++)
            printf("  %-7s  %s\n", commands[i].name, commands[i].summary);
    } else {
        printf("\n%s.\n", commands[sub].summary);
    }
    for (size_t i = 0; i < sizeof sections / sizeof *sections; i++)
        print_section(&sections[i], bit);
    if (sub == 0)
        printf("\nRun '%s COMMAND -h' for the options of one command.\n"
               "\nExample:\n  %s -I include -D DEBUG -o prog prog.c -- -O2\n",
               argv0, argv0);
    printf("\n");
}
