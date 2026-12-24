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

// End-to-end test of `cccc --watch`: runs the real binary on temp programs,
// edits them and reads what it prints. The binary is $CCCC_BIN, else
// build/cccc, else ./cccc; the test is skipped when none exists.

#define _GNU_SOURCE // posix_openpt and friends on glibc

#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int  failed = 0;
static char cccc[PATH_MAX];
static char root[PATH_MAX];

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

typedef struct {
    pid_t  pid;
    int    fd;
    int    in; // where input goes: a pipe, or the pty master (== fd)
    char   buf[1 << 16];
    size_t len;
} Child;

static void write_file(const char *dir, const char *name, const char *text) {
    char p[PATH_MAX + 64];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "w");
    if (!f) {
        perror(p);
        exit(2);
    }
    if (strstr(text, "cccc::comptime"))
        fputs("#pragma cccc comptime include <cccc/reflection.h>\n", f);
    fputs(text, f);
    fclose(f);
}

static void spawn(Child *c, const char *dir, char *const argv[]) {
    int pipefd[2];
    if (pipe(pipefd) != 0)
        exit(2);
    c->pid = fork();
    if (c->pid == 0) {
        if (chdir(dir) != 0)
            _exit(127);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        execv(cccc, argv);
        _exit(127);
    }
    close(pipefd[1]);
    c->fd  = pipefd[0];
    c->len = 0;
}

static void reap(Child *c) {
    kill(c->pid, SIGKILL);
    waitpid(c->pid, NULL, 0);
    close(c->fd);
}

// Waits until the output after `from` contains `needle`. Returns the offset
// just past it, or -1 on timeout.
static long wait_for(Child *c, const char *needle, size_t from, int ms) {
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        c->buf[c->len] = 0;
        if (from <= c->len) {
            char *hit = strstr(c->buf + from, needle);
            if (hit)
                return (long)(hit - c->buf) + (long)strlen(needle);
        }
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        long left = ms - ((now.tv_sec - t0.tv_sec) * 1000 +
                          (now.tv_nsec - t0.tv_nsec) / 1000000);
        if (left <= 0)
            return -1;
        struct pollfd p = {.fd = c->fd, .events = POLLIN};
        if (poll(&p, 1, (int)left) > 0) {
            ssize_t n =
                read(c->fd, c->buf + c->len, sizeof c->buf - c->len - 1);
            if (n > 0)
                c->len += (size_t)n;
            else if (n == 0)
                return -1;
        }
    }
}

#define EXPECT(c, needle, from, what)                                          \
    ({                                                                         \
        long at_ = wait_for(c, needle, from, 15000);                           \
        CHECK(at_ >= 0, "%s: never saw '%s'; output:\n%s", what, needle,       \
              (c)->buf);                                                       \
        at_ < 0 ? (long)(c)->len : at_;                                        \
    })

static const char *LOOP_F =
    "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
    "int f(void) { return %d; }\n"
    "int main(void) {\n"
    "    for (int i = 0; i < 400; i++) {\n"
    "        printf(\"f=%%d\\n\", f());\n"
    "        fflush(stdout);\n"
    "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
    "    }\n"
    "    return 0;\n"
    "}\n";

// A saved change that calls a comptime function is expanded in the running
// program, and so is the function that calls one that changed.
static void test_comptime_reload(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "[[cccc::comptime]] Node *val(void) { return MakeIntLiteral(%d); }\n"
        "int f(void) { return %s; }\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"c=%%d\\n\", f());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, 42, "1");
    write_file(dir, "ct.c", src);
    char *argv[] = {cccc, "run", "--watch", "ct.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "c=1\n", 0, "comptime reload: first run");
    snprintf(src, sizeof src, FMT, 42, "val() + 1");
    write_file(dir, "ct.c", src);
    at = EXPECT(&c, "c=43\n", (size_t)at, "comptime reload: call expands");
    snprintf(src, sizeof src, FMT, 7, "val() + 1");
    write_file(dir, "ct.c", src);
    at = EXPECT(&c, "c=8\n", (size_t)at,
                "comptime reload: changed comptime expands");
    reap(&c);
}

// A comptime block's declarations, an untagged struct typedef included, are
// queued once per reload, not stacked.
static void test_comptime_block_reload(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "#include <cccc/reflection.h>\n"
        "#pragma cccc comptime begin\n"
        "typedef struct { int v; } Ctx;\n"
        "#pragma cccc comptime end\n"
        "[[cccc::comptime]] Node *val(void) {\n"
        "    Ctx c = {%d};\n"
        "    return MakeIntLiteral(c.v);\n"
        "}\n"
        "int f(void) { return val(); }\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"b=%%d\\n\", f());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, 5);
    write_file(dir, "blk.c", src);
    char *argv[] = {cccc, "run", "--watch", "blk.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "b=5\n", 0, "comptime block reload: first run");
    snprintf(src, sizeof src, FMT, 9);
    write_file(dir, "blk.c", src);
    at = EXPECT(&c, "b=9\n", (size_t)at, "comptime block reload: changed value");
    snprintf(src, sizeof src, FMT, 11);
    write_file(dir, "blk.c", src);
    EXPECT(&c, "b=11\n", (size_t)at, "comptime block reload: second change");
    reap(&c);
}

static void test_hot_reload(const char *dir) {
    char src[2048];
    snprintf(src, sizeof src, LOOP_F, 1);
    write_file(dir, "p.c", src);
    char *argv[] = {cccc, "run", "--watch", "p.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "f=1\n", 0, "hot reload: first run");
    snprintf(src, sizeof src, LOOP_F, 2);
    write_file(dir, "p.c", src);
    at = EXPECT(&c, "1 changed", (size_t)at, "hot reload: reload message");
    EXPECT(&c, "f=2\n", (size_t)at, "hot reload: new code runs");
    reap(&c);
}

static void test_refused_reload(const char *dir) {
    const char *v1 = "#include <stdio.h>\n#include <threads.h>\n#include "
                     "<time.h>\nint f(int x) { return x; }\n"
                     "int main(void) {\n"
                     "    for (int i = 0; i < 400; i++) {\n"
                     "        printf(\"v=%d\\n\", f(1));\n"
                     "        fflush(stdout);\n"
                     "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
                     "    }\n"
                     "    return 0;\n"
                     "}\n";
    write_file(dir, "r.c", v1);
    char *argv[] = {cccc, "run", "--watch", "r.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "v=1\n", 0, "refused reload: first run");
    // A signature change is refused; the old code keeps running.
    const char *v2 = "#include <stdio.h>\n"
                     "#include <threads.h>\n#include <time.h>\nint f(int x, "
                     "int y) { return x + y; }\n"
                     "int main(void) {\n"
                     "    for (int i = 0; i < 400; i++) {\n"
                     "        printf(\"v=%d\\n\", f(1, 5));\n"
                     "        fflush(stdout);\n"
                     "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
                     "    }\n"
                     "    return 0;\n"
                     "}\n";
    write_file(dir, "r.c", v2);
    at = EXPECT(&c, "error", (size_t)at, "refused reload: error reported");
    EXPECT(&c, "v=1\n", (size_t)at, "refused reload: old code keeps running");
    reap(&c);
}

// A comptime builtin that fails on save leaves the program running.
static void test_comptime_error_reload(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "[[cccc::comptime]] void gen(void) {\n"
        "    Obj *f = MakeFunction(\"get\", GetType(\"%s\"));\n"
        "    WithFn(f) { FnSetBody(f, MakeReturn(MakeIntLiteral(%d))); }\n"
        "}\n"
        "gen();\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"g=%%d\\n\", get());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, "int", 1);
    write_file(dir, "ce.c", src);
    char *argv[] = {cccc, "run", "--watch", "ce.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "g=1\n", 0, "comptime error: first run");
    snprintf(src, sizeof src, FMT, "nope", 2);
    write_file(dir, "ce.c", src);
    at = EXPECT(&c, "unknown type name", (size_t)at, "comptime error: reported");
    at = EXPECT(&c, "g=1\n", (size_t)at, "comptime error: old code runs");
    snprintf(src, sizeof src, FMT, "int", 3);
    write_file(dir, "ce.c", src);
    EXPECT(&c, "g=3\n", (size_t)at, "comptime error: fixed save reloads");
    reap(&c);
}

// A file-scope call keeps naming a global across a save that leaves the
// comptime code alone.
static void test_file_scope_global_reload(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "static int s = 1;\n"
        "[[cccc::comptime]] void gen(void) {\n"
        "    Obj *f = MakeFunction(\"get\", GetType(\"int\"));\n"
        "    WithFn(f) { FnSetBody(f, Quote(\"return s;\")); }\n"
        "}\n"
        "gen();\n"
        "int add(void) { return %d; }\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"s=%%d\\n\", get() + add());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, 0);
    write_file(dir, "fg.c", src);
    char *argv[] = {cccc, "run", "--watch", "fg.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "s=1\n", 0, "file-scope global: first run");
    snprintf(src, sizeof src, FMT, 4);
    write_file(dir, "fg.c", src);
    EXPECT(&c, "s=5\n", (size_t)at, "file-scope global: reloads");
    reap(&c);
}

// A save that calls a function that is never defined leaves the program
// running.
static void test_undefined_reload(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "int nowhere(void);\n"
        "int pad(void) { return %s; }\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"g=%%d\\n\", pad());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, "1");
    write_file(dir, "ud.c", src);
    char *argv[] = {cccc, "run", "--watch", "ud.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "g=1\n", 0, "undefined: first run");
    snprintf(src, sizeof src, FMT, "nowhere()");
    write_file(dir, "ud.c", src);
    at = EXPECT(&c, "undefined function: nowhere", (size_t)at,
                "undefined: reported");
    at = EXPECT(&c, "g=1\n", (size_t)at, "undefined: old code runs");
    snprintf(src, sizeof src, FMT, "3");
    write_file(dir, "ud.c", src);
    EXPECT(&c, "g=3\n", (size_t)at, "undefined: fixed save reloads");
    reap(&c);
}

// A comptime change rebuilds the comptime program; file-scope calls still get
// their arguments.
static void test_rebuild_arguments(const char *dir) {
    static const char *FMT =
        "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
        "[[cccc::comptime]] int rev = %d;\n"
        "[[cccc::comptime]] void gen(const char *code) {\n"
        "    Obj *f = MakeFunction(\"get\", GetType(\"int\"));\n"
        "    WithFn(f) { FnSetBody(f, Quote(code)); }\n"
        "}\n"
        "gen(\"return %d;\");\n"
        "int main(void) {\n"
        "    for (int i = 0; i < 400; i++) {\n"
        "        printf(\"g=%%d\\n\", get());\n"
        "        fflush(stdout);\n"
        "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
        "    }\n"
        "    return 0;\n"
        "}\n";
    char src[2048];
    snprintf(src, sizeof src, FMT, 0, 7);
    write_file(dir, "ra.c", src);
    char *argv[] = {cccc, "run", "--watch", "ra.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "g=7\n", 0, "rebuild arguments: first run");
    snprintf(src, sizeof src, FMT, 1, 9);
    write_file(dir, "ra.c", src);
    EXPECT(&c, "g=9\n", (size_t)at, "rebuild arguments: reloads");
    reap(&c);
}

// Two files share a header; saving a header reloads the file that includes
// it, also a header that file only started to include after an earlier reload.
static void test_header_reload(const char *dir) {
    write_file(dir, "h_main.c",
               "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
               "int fb(void);\n"
               "int main(void) {\n"
               "    for (int i = 0; i < 400; i++) {\n"
               "        printf(\"fb=%d\\n\", fb());\n"
               "        fflush(stdout);\n"
               "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
               "    }\n"
               "    return 0;\n"
               "}\n");
    write_file(dir, "h_b.h", "#define B 1\n");
    write_file(dir, "h_c.h", "#define C 10\n");
    write_file(dir, "h_b.c", "#include \"h_b.h\"\nint fb(void) { return B; }\n");
    char *argv[] = {cccc, "run", "--watch", "h_main.c", "h_b.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "fb=1\n", 0, "header reload: first run");

    write_file(dir, "h_b.h", "#define B 2\n");
    at = EXPECT(&c, "reloaded h_b.c: 1 changed", (size_t)at,
                "header reload: includer reloaded");
    at = EXPECT(&c, "fb=2\n", (size_t)at, "header reload: new header value");

    write_file(dir, "h_b.c",
               "#include \"h_b.h\"\n#include \"h_c.h\"\n"
               "int fb(void) { return B + C; }\n");
    at = EXPECT(&c, "fb=12\n", (size_t)at, "header reload: new include");

    write_file(dir, "h_c.h", "#define C 20\n");
    at = EXPECT(&c, "reloaded h_b.c: 1 changed", (size_t)at,
                "header reload: header added by a reload is watched");
    EXPECT(&c, "fb=22\n", (size_t)at, "header reload: new header value (2)");
    reap(&c);
}

// Runs `cccc` with stdin and stdout on a pipe, or on a pty (a terminal, so
// the REPL line editor is in use).
static void spawn_repl(Child *c, const char *dir, char *const argv[],
                       bool pty) {
    int in[2], out[2];
    int master = -1;
    if (pty) {
        master = posix_openpt(O_RDWR | O_NOCTTY);
        if (master < 0 || grantpt(master) || unlockpt(master))
            exit(2);
    } else if (pipe(in) != 0 || pipe(out) != 0)
        exit(2);
    c->pid = fork();
    if (c->pid == 0) {
        if (chdir(dir) != 0)
            _exit(127);
        if (pty) {
            setsid();
            int slave = open(ptsname(master), O_RDWR);
            if (slave < 0)
                _exit(127);
            ioctl(slave, TIOCSCTTY, 0);
            dup2(slave, STDIN_FILENO);
            dup2(slave, STDOUT_FILENO);
            dup2(slave, STDERR_FILENO);
        } else {
            dup2(in[0], STDIN_FILENO);
            dup2(out[1], STDOUT_FILENO);
            dup2(out[1], STDERR_FILENO);
        }
        execv(cccc, argv);
        _exit(127);
    }
    if (pty) {
        c->fd = c->in = master;
    } else {
        close(in[0]);
        close(out[1]);
        c->in = in[1];
        c->fd = out[0];
    }
    c->len = 0;
}

static void send_line(Child *c, const char *line) {
    if (write(c->in, line, strlen(line)) < 0)
        perror("write");
}

// `:load` a file, edit it, and see the reload without typing anything. A
// terminal's Enter key sends CR; a pipe needs LF.
static void test_repl_watch(const char *dir, bool pty) {
    const char *what = pty ? "repl watch (pty)" : "repl watch (pipe)";
    const char *nl   = pty ? "\r" : "\n";
    char        cmd[64];
    write_file(dir, "rw.c", "int f(void) { return 41; }\n");
    char *argv[] = {cccc, "repl", "--watch", NULL};
    Child c;
    spawn_repl(&c, dir, argv, pty);
    snprintf(cmd, sizeof cmd, ":load rw.c%s", nl);
    send_line(&c, cmd);
    snprintf(cmd, sizeof cmd, "f()%s", nl);
    send_line(&c, cmd);
    long at = EXPECT(&c, "(int) 41", 0, what);
    write_file(dir, "rw.c", "int f(void) { return 42; }\n");
    at = EXPECT(&c, "reloaded rw.c: 1 changed", (size_t)at, what);
    send_line(&c, cmd);
    at = EXPECT(&c, "(int) 42", (size_t)at, what);
    if (pty) {
        // A save while a line is half typed keeps the line.
        send_line(&c, "f(");
        write_file(dir, "rw.c", "int f(void) { return 43; }\n");
        at = EXPECT(&c, "reloaded rw.c: 1 changed", (size_t)at,
                    "repl watch (pty): half-typed line");
        send_line(&c, ")\r");
        EXPECT(&c, "(int) 43", (size_t)at,
               "repl watch (pty): half-typed line completes");
    }
    if (c.in != c.fd)
        close(c.in);
    reap(&c);
}

// A header that a `:load`-ed file includes is watched from the start.
static void test_repl_watch_header(const char *dir) {
    const char *what = "repl watch (header)";
    write_file(dir, "rh.h", "#define RH 41\n");
    write_file(dir, "rh.c", "#include \"rh.h\"\nint f(void) { return RH; }\n");
    char *argv[] = {cccc, "repl", "--watch", NULL};
    Child c;
    spawn_repl(&c, dir, argv, false);
    send_line(&c, ":load rh.c\n");
    send_line(&c, "f()\n");
    long at = EXPECT(&c, "(int) 41", 0, what);
    write_file(dir, "rh.h", "#define RH 42\n");
    at = EXPECT(&c, "reloaded rh.c: 1 changed", (size_t)at, what);
    send_line(&c, "f()\n");
    EXPECT(&c, "(int) 42", (size_t)at, what);
    close(c.in);
    reap(&c);
}

static void test_restart(const char *dir) {
    write_file(dir, "s.c",
               "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
               "int main(void) { puts(\"started A\"); fflush(stdout);"
               " thrd_sleep(&(struct timespec){30, 0}, 0); return 0; }\n");
    char *argv[] = {cccc, "run", "--watch", "--watch-restart", "s.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "started A", 0, "restart: first run");
    write_file(dir, "s.c",
               "#include <stdio.h>\n#include <threads.h>\n#include <time.h>\n"
               "int main(void) { puts(\"started B\"); fflush(stdout);"
               " thrd_sleep(&(struct timespec){30, 0}, 0); return 0; }\n");
    EXPECT(&c, "started B", (size_t)at, "restart: program restarted");
    reap(&c);
}

static void test_exit_waits(const char *dir) {
    write_file(
        dir, "e.c",
        "#include <stdio.h>\nint main(void) { puts(\"run 1\"); return 3; }\n");
    char *argv[] = {cccc, "run", "--watch", "e.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "exited with 3; waiting", 0, "exit: waits for change");
    write_file(
        dir, "e.c",
        "#include <stdio.h>\nint main(void) { puts(\"run 2\"); return 0; }\n");
    EXPECT(&c, "run 2", (size_t)at, "exit: runs again after a change");
    reap(&c);
}

// A program with one test; `f` returns `v`, and the test passes below 5.
static void write_gated(const char *dir, const char *name, int v) {
    char src[2048];
    snprintf(src, sizeof src,
             "#include <cccc/testing.h>\n#include <stdio.h>\n"
             "#include <threads.h>\n#include <time.h>\n"
             "int f(void) { return %d; }\n"
             "[[cccc::test(return = 42)]]\n"
             "int t(void) { return f() < 5 ? 42 : 0; }\n"
             "int main(void) {\n"
             "    for (int i = 0; i < 400; i++) {\n"
             "        printf(\"f=%%d\\n\", f());\n"
             "        fflush(stdout);\n"
             "        thrd_sleep(&(struct timespec){0, 50000000}, 0);\n"
             "    }\n"
             "    return 0;\n"
             "}\n",
             v);
    write_file(dir, name, src);
}

// run --testing --watch: a save is reloaded only when the suite passes.
static void test_gated_reload(const char *dir) {
    write_gated(dir, "g.c", 1);
    char *argv[] = {cccc, "run", "--testing", "--watch", "g.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "f=1\n", 0, "gated reload: first run");
    write_gated(dir, "g.c", 9);
    at = EXPECT(&c, "the running code is unchanged", (size_t)at,
                "gated reload: a failing suite blocks the reload");
    at = EXPECT(&c, "f=1\n", (size_t)at, "gated reload: old code keeps running");
    CHECK(!strstr(c.buf + at, "f=9"), "gated reload: the failing edit ran");
    write_gated(dir, "g.c", 3);
    at = EXPECT(&c, "1 changed", (size_t)at, "gated reload: green edit reloads");
    EXPECT(&c, "f=3\n", (size_t)at, "gated reload: new code runs");
    reap(&c);
}

// A suite that fails before the first run waits for a save instead of exiting.
static void test_gated_start_waits(const char *dir) {
    write_gated(dir, "gs.c", 9);
    char *argv[] = {cccc, "run", "--testing", "--watch", "gs.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "tests failed with 1; waiting", 0,
                     "gated start: waits for a save");
    write_gated(dir, "gs.c", 1);
    EXPECT(&c, "f=1\n", (size_t)at, "gated start: runs once the suite passes");
    reap(&c);
}

// A bare --testing --watch runs the suite again on every save.
static void test_testing_watch(const char *dir) {
    write_gated(dir, "ts.c", 1);
    char *argv[] = {cccc, "--testing", "--watch", "ts.c", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "tests finished with 0; waiting", 0,
                     "testing watch: first run");
    write_gated(dir, "ts.c", 9);
    at = EXPECT(&c, "tests finished with 1; waiting", (size_t)at,
                "testing watch: reruns on a save");
    write_gated(dir, "ts.c", 2);
    EXPECT(&c, "tests finished with 0; waiting", (size_t)at,
           "testing watch: reruns after the fix");
    reap(&c);
}

static void test_build(const char *dir) {
    char sub[PATH_MAX + 64];
    snprintf(sub, sizeof sub, "%s/src", dir);
    mkdir(sub, 0755);
    snprintf(sub, sizeof sub, "%s/inc", dir);
    mkdir(sub, 0755);
    write_file(dir, "inc/msg.h", "#define MSG \"one\"\n");
    write_file(dir, "src/app.c",
               "#include <stdio.h>\n#include \"msg.h\"\n"
               "int main(void) { puts(MSG); return 0; }\n");
    write_file(dir, "build.c",
               "#include <stdio.h>\n#include <cccc/building.h>\n"
               "int main(int argc, char **argv) {\n"
               "    Builder *ctx = BuildNew(argc, argv);\n"
               "    BuildTarget *app = Executable(ctx, \"app\");\n"
               "    AddSource(app, \"src/app.c\");\n"
               "    AddInclude(app, \"inc\");\n"
               "    if (BuildWatching(ctx))\n"
               "        puts(\"(watching)\");\n"
               "    return BuildDefault(ctx);\n"
               "}\n");
    // build --watch rebuilds on a change.
    char *argv[] = {cccc, "build", "--watch", "build.c", "-q", NULL};
    Child c;
    spawn(&c, dir, argv);
    long at = EXPECT(&c, "(watching)", 0, "build: BuildWatching is true");
    at      = EXPECT(&c, "build succeeded", (size_t)at, "build: first build");
    at      = EXPECT(&c, "waiting for changes", (size_t)at, "build: waits");

    // A header the compiler reported triggers a rebuild.
    write_file(dir, "inc/msg.h", "#define MSG \"two\"\n");
    at = EXPECT(&c, "build succeeded", (size_t)at, "build: header edit");
    at = EXPECT(&c, "waiting for changes", (size_t)at, "build: waits again");

    // Touching the build's own output does not.
    char out[PATH_MAX + 64];
    snprintf(out, sizeof out, "%s/build/bin/app", dir);
    FILE *f = fopen(out, "a");
    if (f) {
        fputc('\n', f);
        fclose(f);
    }
    CHECK(wait_for(&c, "build succeeded", (size_t)at, 2500) < 0,
          "build: output change must not rebuild");

    // A broken script waits for the fix.
    write_file(dir, "build.c", "int main( {\n");
    at = EXPECT(&c, "failed with", (size_t)at, "build: broken script waits");
    reap(&c);
}

static void remove_tree(const char *path) {
    DIR *d = opendir(path);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            char child[PATH_MAX + 300];
            snprintf(child, sizeof child, "%s/%s", path, e->d_name);
            struct stat st;
            if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode))
                remove_tree(child);
            else
                unlink(child);
        }
        closedir(d);
    }
    rmdir(path);
}

static bool find_cccc(void) {
    const char *candidates[] = {getenv("CCCC_BIN"), "build/cccc", "./cccc"};
    for (size_t i = 0; i < sizeof candidates / sizeof *candidates; i++)
        if (candidates[i] && realpath(candidates[i], cccc) &&
            access(cccc, X_OK) == 0)
            return true;
    return false;
}

int main(void) {
    alarm(240);
    if (!find_cccc()) {
        printf("SKIP: watch cli (no cccc binary; set CCCC_BIN)\n");
        return 0;
    }
    char tmpl[] = "/tmp/cccc_watch_cli_XXXXXX";
    if (!mkdtemp(tmpl))
        return 2;
    realpath(tmpl, root);

    test_hot_reload(root);
    test_refused_reload(root);
    test_comptime_error_reload(root);
    test_undefined_reload(root);
    test_rebuild_arguments(root);
    test_file_scope_global_reload(root);
    test_comptime_reload(root);
    test_comptime_block_reload(root);
    test_header_reload(root);
    test_repl_watch(root, false);
    test_repl_watch(root, true);
    test_repl_watch_header(root);
    test_restart(root);
    test_exit_waits(root);
    test_gated_reload(root);
    test_gated_start_waits(root);
    test_testing_watch(root);
    test_build(root);

    remove_tree(root);
    if (!failed)
        printf("PASS: watch cli\n");
    return failed;
}
