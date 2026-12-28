// testcheck -- run one loose test file against a cccc binary.
//
//   testcheck [--timeout SECS] [--native | --leaks | --asan] [--suite]
//             <cccc> <test.c>
//   testcheck --lint <test.c>...        compile every pattern, run nothing
//
// --suite treats the file as a tests/suites/ suite: no CCCC_FLAGS means
// `--testing`.
//
// --leaks reruns a passing test under `leaks -atExit` (macOS) or valgrind
// (elsewhere) and fails on a leak in cccc itself; --testing children are not
// followed. Guest malloc is made visible with -V unless the test needs the VM
// heap (-V, --testing, or CCCC_LEAKS_KEEP_VM_HEAP). An
// EXPECT_COMPILE_ERROR test is not rerun: error() exits without teardown.
//
// --asan is for a sanitizer build of cccc: any sanitizer report fails the test,
// also when it expects an error.
//
// --native builds the test as a native executable and runs the binary (a --testing
// test runs as --testing=native). It skips tests that expect a compile error,
// carry CCCC_NATIVE_SKIP, or pick their own output mode (-c, -m, -o, -E,
// --build*, --watch).
//
// The test's leading comment block carries the directives:
//   CCCC_FLAGS: <flags>            extra cccc arguments (whitespace split)
//   CCCC_RUN_ARGS: <args>          arguments for the test program (after --)
//   CCCC_EXPECT_STDOUT: <regex>    stdout must match   (repeatable, all apply)
//   CCCC_REJECT_STDOUT: <regex>    stdout must not match
//   CCCC_EXPECT_STDERR: <regex>    stdout+stderr must match
//   CCCC_REJECT_STDERR: <regex>    stdout+stderr must not match
//   EXPECT_COMPILE_ERROR           cccc fails with a diagnostic
//   EXPECT_RUNTIME_ERROR           the program exits 255
//   CCCC_NATIVE_SKIP[: reason]     left out of the --native pass
//   CCCC_NATIVE_GCC_MACOS_SKIP: reason
//                                  left out of the --native pass when the
//                                  host cc is gcc on macOS
//   CCCC_VM_SKIP: reason           left out of the default (VM) pass; only
//                                  --native runs it
//   CCCC_ENV: NAME=value           environment variable for cccc and the
//                                  program (repeatable)
//   CCCC_NO_INCLUDE_DIR            do not pass -I./include (headers come from
//                                  the embedded table, as under --native)
//   CCCC_HOST_CC[: flags]          the stdout (-m, --lowered -o /dev/stdout)
//                                  must compile as C with $CC (default cc)
//   CCCC_EXPECT_LEAK[: reason]     a leak found by --leaks is not a failure
//   CCCC_LEAKS_KEEP_VM_HEAP        --leaks does not inject -V
//   CCCC_LEAKS_SKIP: reason        left out of the --leaks pass
//   CCCC_ASAN_SKIP: reason         left out of the --asan pass
//   CCCC_SAFETY_OFF: names -- why  suites only: detectors test_safety leaves off
// Otherwise the program must exit 42 (see pass_rule()).
//
// EXPECT patterns for TAP `ok N` lines are written `^ok N`; an unanchored `ok`
// also matches inside `not ok`. A --testing run additionally fails on any
// `not ok` / `✗` / JSON fail or timeout line that no EXPECT pattern matches.
//
// Patterns are POSIX ERE with a few Python-style escapes translated
// (translate_pattern()). STDOUT patterns see `.` match newlines and `^`/`$`
// anchor at line boundaries; STDERR patterns use REG_NEWLINE.

#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <regex.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../src/cccc/kill_tree.h"

#define MAX_PATTERNS 32
#define MAX_ARGS     64
#define OUTPUT_CAP   (64u << 20)

typedef struct {
    char *flags[MAX_ARGS];
    int   nflags;
    char *run_args[MAX_ARGS];
    int   nrun_args;
    char *build_words[MAX_ARGS]; // flags after `build`: they follow the file
    int   nbuild_words;
    char *cc_words[MAX_ARGS]; // flags after `--`: host cc words, native only
    int   ncc_words;
    char *expect_out[MAX_PATTERNS], *reject_out[MAX_PATTERNS];
    char *expect_err[MAX_PATTERNS], *reject_err[MAX_PATTERNS];
    int   nexpect_out, nreject_out, nexpect_err, nreject_err;
    int   compile_error, runtime_error;
    int   testing, build, drives_output;
    char *native_skip, *native_gcc_macos_skip, *leaks_skip, *asan_skip, *vm_skip;
    char *host_cc[MAX_ARGS];
    int   nhost_cc, host_cc_check, no_include_dir;
    char *env[MAX_ARGS];
    int   nenv;
    int   expect_leak, leaks_keep_vm_heap;
} Header;

typedef struct {
    char  *data;
    size_t len, cap;
} Buf;

static void die(const char *fmt, ...)
    __attribute__((noreturn, format(printf, 1, 2)));

static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(2);
}

static void split_words(char **out, int *n, char *s) {
    for (char *tok = strtok(s, " \t"); tok; tok = strtok(NULL, " \t")) {
        if (*n >= MAX_ARGS)
            die("too many arguments in header");
        out[(*n)++] = strdup(tok);
    }
}

static void add_pattern(char **list, int *n, const char *v, const char *file,
                        int must_match) {
    if (*n >= MAX_PATTERNS)
        die("%s: too many patterns", file);
    // `ok 2 - x` also matches inside `not ok 2 - x`.
    if (must_match && !strncmp(v, "ok ", 3))
        die("%s: pattern '%s' must be anchored as '^%s'", file, v, v);
    list[(*n)++] = strdup(v);
}

static int is_name_char(int c) {
    return isupper(c) || isdigit(c) || c == '_';
}

// Applies one anchored directive at *p; returns the rest of the line to scan
// for a chained bare directive, or NULL when the line is consumed.
static char *apply_directive(Header *h, char *p, const char *file) {
    static const struct {
        const char *name;
        int         id;
    } value_dirs[] = {
        {"CCCC_FLAGS", 0},         {"CCCC_RUN_ARGS", 1},
        {"CCCC_EXPECT_STDOUT", 2}, {"CCCC_REJECT_STDOUT", 3},
        {"CCCC_EXPECT_STDERR", 4}, {"CCCC_REJECT_STDERR", 5},
    };
    char *e = p;
    while (is_name_char((unsigned char)*e))
        e++;
    size_t len = (size_t)(e - p);
    if (!len)
        return NULL;
    char name[64];
    if (len >= sizeof(name))
        return NULL;
    memcpy(name, p, len);
    name[len] = '\0';

    if (*e == ':') {
        char *v = e + 1;
        while (*v == ' ' || *v == '\t')
            v++;
        size_t vl = strlen(v);
        while (vl && isspace((unsigned char)v[vl - 1]))
            vl--;
        if (vl >= 2 && v[vl - 2] == '*' && v[vl - 1] == '/') {
            vl -= 2;
            while (vl && isspace((unsigned char)v[vl - 1]))
                vl--;
        }
        v[vl] = '\0';
        for (size_t i = 0; i < sizeof(value_dirs) / sizeof(*value_dirs); i++) {
            if (strcmp(name, value_dirs[i].name))
                continue;
            switch (value_dirs[i].id) {
                case 0:
                    split_words(h->flags, &h->nflags, v);
                    break;
                case 1:
                    split_words(h->run_args, &h->nrun_args, v);
                    break;
                case 2:
                    add_pattern(h->expect_out, &h->nexpect_out, v, file, 1);
                    break;
                case 3:
                    add_pattern(h->reject_out, &h->nreject_out, v, file, 0);
                    break;
                case 4:
                    add_pattern(h->expect_err, &h->nexpect_err, v, file, 1);
                    break;
                case 5:
                    add_pattern(h->reject_err, &h->nreject_err, v, file, 0);
                    break;
            }
            return NULL;
        }
        if (!strcmp(name, "CCCC_NATIVE_SKIP")) {
            h->native_skip = strdup(*v ? v : "CCCC_NATIVE_SKIP");
            return NULL;
        }
        if (!strcmp(name, "CCCC_NATIVE_GCC_MACOS_SKIP")) {
            h->native_gcc_macos_skip = strdup(*v ? v : name);
            return NULL;
        }
        if (!strcmp(name, "CCCC_NO_INCLUDE_DIR")) {
            h->no_include_dir = 1;
            return NULL;
        }
        if (!strcmp(name, "CCCC_HOST_CC")) {
            h->host_cc_check = 1;
            split_words(h->host_cc, &h->nhost_cc, v);
            return NULL;
        }
        if (!strcmp(name, "CCCC_VM_SKIP")) {
            h->vm_skip = strdup(*v ? v : "CCCC_VM_SKIP");
            return NULL;
        }
        if (!strcmp(name, "CCCC_ENV")) {
            if (!strchr(v, '=') || *v == '=')
                die("%s: CCCC_ENV wants NAME=value", file);
            if (h->nenv >= MAX_ARGS)
                die("%s: too many CCCC_ENV lines", file);
            h->env[h->nenv++] = strdup(v);
            return NULL;
        }
        if (!strcmp(name, "CCCC_LEAKS_SKIP")) {
            h->leaks_skip = strdup(*v ? v : "CCCC_LEAKS_SKIP");
            return NULL;
        }
        if (!strcmp(name, "CCCC_ASAN_SKIP")) {
            h->asan_skip = strdup(*v ? v : "CCCC_ASAN_SKIP");
            return NULL;
        }
        if (!strcmp(name, "CCCC_SAFETY_OFF")) // read by build.c's test_safety
            return NULL;
        if (!strcmp(name, "CCCC_EXPECT_LEAK")) {
            h->expect_leak = 1;
            return NULL;
        }
        if (!strcmp(name, "CCCC_LEAKS_KEEP_VM_HEAP")) {
            h->leaks_keep_vm_heap = 1;
            return NULL;
        }
        if (!strcmp(name, "EXPECT_COMPILE_ERROR")) {
            h->compile_error = 1;
            return NULL;
        }
        if (!strcmp(name, "EXPECT_RUNTIME_ERROR")) {
            h->runtime_error = 1;
            return NULL;
        }
        if (!strncmp(name, "CCCC_", 5))
            die("%s: unknown directive %s", file, name);
        return NULL;
    }
    if (*e && !isspace((unsigned char)*e))
        return NULL;
    if (!strcmp(name, "CCCC_EXPECT_LEAK")) {
        h->expect_leak = 1;
        return e;
    }
    if (!strcmp(name, "CCCC_HOST_CC")) {
        h->host_cc_check = 1;
        return e;
    }
    if (!strcmp(name, "CCCC_NO_INCLUDE_DIR")) {
        h->no_include_dir = 1;
        return e;
    }
    if (!strcmp(name, "CCCC_LEAKS_KEEP_VM_HEAP")) {
        h->leaks_keep_vm_heap = 1;
        return e;
    }
    if (!strcmp(name, "EXPECT_COMPILE_ERROR")) {
        h->compile_error = 1;
        return e;
    }
    if (!strcmp(name, "EXPECT_RUNTIME_ERROR")) {
        h->runtime_error = 1;
        return e;
    }
    return NULL;
}

static int drives_output(const char *f) {
    static const char *const exact[] = {
        "-c", "-o", "--watch"};
    for (size_t i = 0; i < sizeof(exact) / sizeof(*exact); i++)
        if (!strcmp(f, exact[i]))
            return 1;
    return !strncmp(f, "--emit", 6);
}

// A flag that only a bare invocation (compile, dump or build) accepts; every
// other test runs under `cccc run` or `cccc test`.
static int bare_only(const char *f) {
    static const char *const exact[] = {"-o", "--out"};
    static const char *const prefix[] = {"-c", "--compile", "--test-run",
                                         "--deps-file", "--emit"};
    for (size_t i = 0; i < sizeof(exact) / sizeof(*exact); i++)
        if (!strcmp(f, exact[i]))
            return 1;
    for (size_t i = 0; i < sizeof(prefix) / sizeof(*prefix); i++)
        if (!strncmp(f, prefix[i], strlen(prefix[i])))
            return 1;
    return 0;
}

// An option only the VM honours; a native build of the same test drops it.
static int vm_only_flag(const char *f) {
    static const char *const exact[] = {"-0", "-1", "-2", "-3",
                                        "-fthread-safety", "-fno-vm-heap",
                                        "-ftrap-fp-divzero", "--vm-profile"};
    for (size_t i = 0; i < sizeof(exact) / sizeof(*exact); i++)
        if (!strcmp(f, exact[i]))
            return 1;
    return !strncmp(f, "--safety=", 9);
}

static int flag_is(const char *f, const char *a, const char *b) {
    return !strcmp(f, a) || (b && !strcmp(f, b));
}

// The subcommand a header's flags select, or NULL for a bare invocation.
static const char *subcommand_for(const Header *h) {
    if (h->build)
        return "build";
    if (h->testing)
        return NULL;
    for (int i = 0; i < h->nflags; i++) {
        if (flag_is(h->flags[i], "--repl", "-r"))
            return "repl";
        if (flag_is(h->flags[i], "--debug", NULL))
            return "debug";
    }
    for (int i = 0; i < h->nflags; i++)
        if (bare_only(h->flags[i]))
            return NULL;
    return "run";
}

// A header flag that the subcommand replaces, and what it becomes (or NULL).
static int replaced_flag(const char *f, const char **to) {
    *to = NULL;
    if (flag_is(f, "--testing", "-t") || !strcmp(f, "--testing=vm"))
        return 1;
    if (!strcmp(f, "--testing=native")) {
        *to = "--native";
        return 1;
    }
    return flag_is(f, "--repl", "-r") || flag_is(f, "--debug", NULL);
}

static int is_subcommand(const char *w) {
    return w && (!strcmp(w, "run") ||
                 !strcmp(w, "debug") || !strcmp(w, "build") ||
                 !strcmp(w, "repl"));
}

static void parse_header(Header *h, const char *file) {
    FILE *f = fopen(file, "r");
    if (!f)
        die("%s: %s", file, strerror(errno));
    char line[8192];
    for (int n = 0; n < 200 && fgets(line, sizeof(line), f); n++) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\n' || *p == '\0')
            continue;
        if (!strncmp(p, "//", 2) || !strncmp(p, "/*", 2))
            p += 2;
        else if (*p == '*' && p[1] != '/')
            p += 1;
        else
            break;
        for (;;) {
            while (*p == ' ' || *p == '\t')
                p++;
            p[strcspn(p, "\r\n")] = '\0';
            char *rest            = apply_directive(h, p, file);
            if (!rest)
                break;
            p = rest;
        }
    }
    fclose(f);
    for (int i = 0; i < h->nflags; i++)
        if (!strcmp(h->flags[i], "build")) {
            h->build = 1;
            h->nbuild_words = h->nflags - i - 1;
            memcpy(h->build_words, h->flags + i + 1,
                   (size_t)h->nbuild_words * sizeof(char *));
            h->nflags = i;
            h->drives_output = 1;
            break;
        }
    if (!h->build)
        for (int i = 0; i < h->nflags; i++)
            if (!strcmp(h->flags[i], "--")) {
                h->ncc_words = h->nflags - i - 1;
                memcpy(h->cc_words, h->flags + i + 1,
                       (size_t)h->ncc_words * sizeof(char *));
                h->nflags = i;
                break;
            }
    for (int i = 0; i < h->nflags; i++) {
        if (!strcmp(h->flags[i], "--testing") ||
            !strncmp(h->flags[i], "--testing=", 10))
            h->testing = 1;
        if (drives_output(h->flags[i]))
            h->drives_output = 1;
    }
}

// ---- pattern translation ---------------------------------------------------

typedef struct {
    char  *s;
    size_t len, cap;
} Str;

static void str_add(Str *o, const char *t) {
    size_t n = strlen(t);
    if (o->len + n + 1 > o->cap) {
        o->cap = (o->len + n + 1) * 2;
        o->s   = realloc(o->s, o->cap);
    }
    memcpy(o->s + o->len, t, n + 1);
    o->len += n;
}

static void str_addc(Str *o, char c) {
    char t[2] = {c, 0};
    str_add(o, t);
}

// Translates Python-style escapes into POSIX ERE. Returns NULL and sets *err
// for anything it cannot express (lookahead, \b, ...), so such patterns get
// rewritten in the test rather than silently changing meaning.
//   outside [...]: \s \S \d \D \w \W \n \t \A \Z \1-\9 (back-references),
//                  (?:, lazy quantifiers,
//                  and, when `multiline`, ^/$ matching at line boundaries
//   inside  [...]: \s \d \w \n \t and backslash-escaped punctuation
//   [\s\S]       : any character including newline
static char *translate_pattern(const char *p, int multiline, const char **err) {
    Str o = {0};
    str_add(&o, "");
    for (size_t i = 0; p[i];) {
        char c = p[i];
        if (c == '[') {
            if (!strncmp(p + i, "[\\s\\S]", 6) ||
                !strncmp(p + i, "[\\S\\s]", 6)) {
                str_add(&o, "(.|\n)");
                i += 6;
                continue;
            }
            str_addc(&o, '[');
            i++;
            if (p[i] == '^')
                str_addc(&o, p[i++]);
            if (p[i] == ']')
                str_addc(&o, p[i++]);
            while (p[i] && p[i] != ']') {
                if (p[i] == '[' && p[i + 1] == ':') {
                    const char *end = strstr(p + i, ":]");
                    if (!end) {
                        *err = "unterminated [:class:]";
                        goto fail;
                    }
                    str_add(&o, "[:");
                    for (const char *q = p + i + 2; q < end; q++)
                        str_addc(&o, *q);
                    str_add(&o, ":]");
                    i = (size_t)(end - p) + 2;
                    continue;
                }
                if (p[i] != '\\') {
                    str_addc(&o, p[i++]);
                    continue;
                }
                char e  = p[i + 1];
                i      += 2;
                switch (e) {
                    case 's':
                        str_add(&o, "[:space:]");
                        break;
                    case 'd':
                        str_add(&o, "[:digit:]");
                        break;
                    case 'w':
                        str_add(&o, "[:alnum:]_");
                        break;
                    case 'n':
                        str_addc(&o, '\n');
                        break;
                    case 't':
                        str_addc(&o, '\t');
                        break;
                    case '\0':
                        *err = "trailing backslash";
                        goto fail;
                    case ']':
                    case '-':
                    case '^':
                        *err = "escaped ]/-/^ inside a bracket expression";
                        goto fail;
                    default:
                        if (isalnum((unsigned char)e)) {
                            *err = "unsupported escape inside a bracket "
                                   "expression";
                            goto fail;
                        }
                        str_addc(&o, e);
                }
            }
            if (p[i] != ']') {
                *err = "unterminated bracket expression";
                goto fail;
            }
            str_addc(&o, p[i++]);
            continue;
        }
        if (c == '\\') {
            char e  = p[i + 1];
            i      += 2;
            switch (e) {
                case 's':
                    str_add(&o, "[[:space:]]");
                    break;
                case 'S':
                    str_add(&o, "[^[:space:]]");
                    break;
                case 'd':
                    str_add(&o, "[0-9]");
                    break;
                case 'D':
                    str_add(&o, "[^0-9]");
                    break;
                case 'w':
                    str_add(&o, "[[:alnum:]_]");
                    break;
                case 'W':
                    str_add(&o, "[^[:alnum:]_]");
                    break;
                case 'n':
                    str_addc(&o, '\n');
                    break;
                case 't':
                    str_addc(&o, '\t');
                    break;
                case 'A':
                    str_addc(&o, '^');
                    break;
                case 'Z':
                    str_addc(&o, '$');
                    break;
                case '1':
                case '2':
                case '3':
                case '4':
                case '5':
                case '6':
                case '7':
                case '8':
                case '9':
                    str_addc(&o, '\\');
                    str_addc(&o, e);
                    break;
                case '\0':
                    *err = "trailing backslash";
                    goto fail;
                default:
                    if (isalnum((unsigned char)e)) {
                        *err = "unsupported escape";
                        goto fail;
                    }
                    str_addc(&o, '\\');
                    str_addc(&o, e);
            }
            continue;
        }
        if (c == '(' && p[i + 1] == '?') {
            if (p[i + 2] == ':') {
                str_addc(&o, '(');
                i += 3;
                continue;
            }
            *err = "(?...) group other than (?:";
            goto fail;
        }
        if ((c == '*' || c == '+' || c == '?') && p[i + 1] == '?') {
            str_addc(&o, c);
            i += 2;
            continue;
        }
        if (multiline && c == '^') {
            str_add(&o, "(^|\n)");
            i++;
            continue;
        }
        if (multiline && c == '$') {
            str_add(&o, "($|\n)");
            i++;
            continue;
        }
        str_addc(&o, c);
        i++;
    }
    return o.s;
fail:
    free(o.s);
    return NULL;
}

static int compile_pattern(regex_t *re, const char *pat, int is_stdout,
                           const char *file, int report) {
    const char *err = NULL;
    char       *t   = translate_pattern(pat, is_stdout, &err);
    if (!t) {
        if (report)
            fprintf(stderr, "%s: pattern /%s/: %s\n", file, pat, err);
        return -1;
    }
    int rc = regcomp(re, t, REG_EXTENDED | (is_stdout ? 0 : REG_NEWLINE));
    if (rc) {
        char msg[256];
        regerror(rc, re, msg, sizeof(msg));
        if (report)
            fprintf(stderr, "%s: pattern /%s/ -> /%s/: %s\n", file, pat, t,
                    msg);
        free(t);
        return -1;
    }
    free(t);
    return 0;
}

// ---- running ---------------------------------------------------------------

static void buf_add(Buf *b, const char *d, size_t n) {
    if (b->len + n + 1 > b->cap) {
        b->cap  = (b->len + n + 1) * 2;
        b->data = realloc(b->data, b->cap);
    }
    memcpy(b->data + b->len, d, n);
    b->len          += n;
    b->data[b->len]  = '\0';
}

// Returns the wait status, or -1 on timeout (child tree killed).
static int run_capture(char *const argv[], Buf *out, Buf *err, int timeout) {
    int po[2], pe[2];
    if (pipe(po) || pipe(pe))
        die("pipe: %s", strerror(errno));
    pid_t pid = fork();
    if (pid < 0)
        die("fork: %s", strerror(errno));
    if (pid == 0) {
        setpgid(0, 0);
        int nul = open("/dev/null", O_RDONLY);
        dup2(nul, 0);
        dup2(po[1], 1);
        dup2(pe[1], 2);
        close(po[0]);
        close(po[1]);
        close(pe[0]);
        close(pe[1]);
        execvp(argv[0], argv);
        fprintf(stderr, "exec %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    close(po[1]);
    close(pe[1]);
    struct pollfd fds[2]   = {{po[0], POLLIN, 0}, {pe[0], POLLIN, 0}};
    Buf          *bufs[2]  = {out, err};
    time_t        deadline = time(NULL) + timeout;
    int           open_fds = 2, timed_out = 0;
    char          chunk[65536];
    while (open_fds > 0) {
        long left = (long)(deadline - time(NULL));
        if (left <= 0) {
            timed_out = 1;
            break;
        }
        int pr = poll(fds, 2, (int)(left > 1000 ? 1000 : left) * 1000);
        if (pr < 0 && errno != EINTR)
            break;
        for (int i = 0; i < 2; i++) {
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP)))
                continue;
            ssize_t n = read(fds[i].fd, chunk, sizeof(chunk));
            if (n > 0) {
                if (bufs[i]->len < OUTPUT_CAP)
                    buf_add(bufs[i], chunk, (size_t)n);
            } else if (n == 0 || errno != EINTR) {
                close(fds[i].fd);
                fds[i].fd = -1;
                open_fds--;
            }
        }
    }
    if (timed_out)
        cc_kill_tree(pid, 1);
    for (int i = 0; i < 2; i++)
        if (fds[i].fd >= 0)
            close(fds[i].fd);
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    kill(-pid, SIGKILL);
    while (waitpid(-1, NULL, WNOHANG) > 0)
        ;
    return timed_out ? -1 : status;
}

// A failed compile prints "error"/"errors generated" or one of the
// diagnostics below.
static int has_diagnostic(const char *out) {
    static const char *const marks[] = {"error", "undefined function",
                                        "undefined global", "cannot open file",
                                        "unknown warning option"};
    for (size_t i = 0; i < sizeof(marks) / sizeof(*marks); i++)
        if (strstr(out, marks[i]))
            return 1;
    // comptime diagnostics: "expected unique generated name, got existing ..."
    return strstr(out, "expected") && strstr(out, " got ");
}

static void print_tail(const char *label, const Buf *b) {
    if (!b->len)
        return;
    const char *p     = b->data + b->len;
    int         lines = 0;
    while (p > b->data && lines < 25)
        if (*--p == '\n')
            lines++;
    if (*p == '\n' && p < b->data + b->len - 1)
        p++;
    fprintf(stderr, "--- %s (tail) ---\n%s%s", label, p,
            b->data[b->len - 1] == '\n' ? "" : "\n");
}

// Exit statuses that pass when no EXPECT_COMPILE_ERROR / EXPECT_RUNTIME_ERROR.
// 42 always; 0 for --testing suites and tests that check stdout; and any
// non-zero status for --testing / --build tests that EXPECT_STDERR a failure.
// The compiler a native build uses: $CCCC_NATIVE_CC, else cc.
static int native_cc_is_gcc_on_macos(void) {
#ifdef __APPLE__
    static int cached = -1;
    if (cached >= 0)
        return cached;
    cached = 0;
    FILE *p =
        popen("${CCCC_NATIVE_CC:-cc} -dM -E - </dev/null 2>/dev/null", "r");
    if (!p)
        return cached;
    char line[512];
    int  gnuc = 0, clang = 0;
    while (fgets(line, sizeof line, p)) {
        gnuc  |= strstr(line, "__GNUC__") != NULL;
        clang |= strstr(line, "__clang__") != NULL;
    }
    pclose(p);
    cached = gnuc && !clang;
    return cached;
#else
    return 0;
#endif
}

static int pass_rule(const Header *h, int code) {
    if (code == 42)
        return 1;
    if (code == 0 && (h->testing || h->nexpect_out))
        return 1;
    if (code != 0 && (h->testing || h->build) && h->nexpect_err)
        return 1;
    return 0;
}

static int check_patterns(const Header *h, const Buf *out, const Buf *err,
                          const char *file) {
    Buf both = {0};
    buf_add(&both, out->data ? out->data : "", out->len);
    buf_add(&both, err->data ? err->data : "", err->len);
    struct {
        char *const *list;
        int          n, is_stdout, want;
        const char  *what;
    } checks[] = {
        {h->expect_out, h->nexpect_out, 1, 1, "stdout to match"},
        {h->reject_out, h->nreject_out, 1, 0, "stdout not to match"},
        {h->expect_err, h->nexpect_err, 0, 1, "stderr to match"},
        {h->reject_err, h->nreject_err, 0, 0, "stderr not to match"},
    };
    int ok = 1;
    for (int c = 0; c < 4 && ok; c++) {
        for (int i = 0; i < checks[c].n && ok; i++) {
            regex_t re;
            if (compile_pattern(&re, checks[c].list[i], checks[c].is_stdout,
                                file, 1))
                die("%s: bad pattern", file);
            const char *hay =
                checks[c].is_stdout ? (out->data ? out->data : "") : both.data;
            int matched = regexec(&re, hay, 0, NULL, 0) == 0;
            regfree(&re);
            if (matched != checks[c].want) {
                fprintf(stderr, "FAIL %s: expected %s: %s\n", file,
                        checks[c].what, checks[c].list[i]);
                ok = 0;
            }
        }
    }
    free(both.data);
    return ok;
}

static int is_failure_line(const char *line) {
    while (*line == ' ' || *line == '\t')
        line++;
    return !strncmp(line, "not ok ", 7) || !strncmp(line, "\xE2\x9C\x97", 3) ||
           strstr(line, "\"status\":\"fail\"") ||
           strstr(line, "\"status\":\"timeout\"");
}

static int line_matches_expect(const Header *h, const char *line,
                               const char *file) {
    struct {
        char *const *list;
        int          n, is_stdout;
    } all[] = {
        {h->expect_out, h->nexpect_out, 1},
        {h->expect_err, h->nexpect_err, 0},
    };
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < all[c].n; i++) {
            regex_t re;
            if (compile_pattern(&re, all[c].list[i], all[c].is_stdout, file, 1))
                die("%s: bad pattern", file);
            int matched = regexec(&re, line, 0, NULL, 0) == 0;
            regfree(&re);
            if (matched)
                return 1;
        }
    return 0;
}

// A --testing run reports every failed or timed-out test; each such line must
// be one the test expects, so a regression cannot hide behind a pattern that
// matches only the passing lines.
static int check_failure_lines(const Header *h, const Buf *out, const Buf *err,
                               const char *file) {
    const Buf *streams[] = {out, err};
    for (int s = 0; s < 2; s++) {
        const char *p = streams[s]->data;
        while (p && *p) {
            size_t n    = strcspn(p, "\n");
            char  *line = strndup(p, n);
            int    bad  = is_failure_line(line) &&
                       !line_matches_expect(h, line, file);
            if (bad)
                fprintf(stderr, "FAIL %s: unexpected failure line: %s\n", file,
                        line);
            free(line);
            if (bad)
                return 0;
            p += n + (p[n] == '\n');
        }
    }
    return 1;
}

static int lint(char **files, int n) {
    int bad = 0;
    for (int i = 0; i < n; i++) {
        Header h = {0};
        parse_header(&h, files[i]);
        regex_t re;
        struct {
            char **list;
            int    n, is_stdout;
        } all[] = {
            {h.expect_out, h.nexpect_out, 1},
            {h.reject_out, h.nreject_out, 1},
            {h.expect_err, h.nexpect_err, 0},
            {h.reject_err, h.nreject_err, 0},
        };
        for (int c = 0; c < 4; c++)
            for (int j = 0; j < all[c].n; j++) {
                if (compile_pattern(&re, all[c].list[j], all[c].is_stdout,
                                    files[i], 1))
                    bad++;
                else
                    regfree(&re);
            }
    }
    return bad ? 1 : 0;
}

// ---- --leaks ---------------------------------------------------------------

static int uses_vm_heap(const Header *h) {
    static const char *const flags[] = {"-fno-vm-heap"};
    for (int i = 0; i < h->nflags; i++)
        for (size_t j = 0; j < sizeof(flags) / sizeof(*flags); j++)
            if (!strcmp(h->flags[i], flags[j]))
                return 1;
    return 0;
}

// Reruns `args` under the platform's leak tool. Returns 1 on a leak (or a
// tool failure, with *why set).
static int leak_pass(const Header *h, char *const *args, int timeout,
                     const char **why, Buf *out, Buf *err) {
    char *argv[MAX_ARGS * 2 + 16];
    int   n = 0;
#ifdef __APPLE__
    argv[n++] = "/usr/bin/leaks";
    argv[n++] = "-atExit";
    argv[n++] = "--";
#else
    argv[n++] = "valgrind";
    argv[n++] = "--leak-check=full";
    argv[n++] = "--errors-for-leak-kinds=definite,indirect,possible";
    argv[n++] = "--error-exitcode=99";
    argv[n++] = "--quiet";
#endif
    argv[n++] = args[0];
    int first = 1;
    if (is_subcommand(args[1])) // -fno-vm-heap belongs after the subcommand
        argv[n++] = args[first++];
    if (!h->testing && !h->leaks_keep_vm_heap && !uses_vm_heap(h))
        argv[n++] = "-fno-vm-heap";
    for (int i = first; args[i]; i++)
        argv[n++] = args[i];
    argv[n]    = NULL;

    int status = run_capture(argv, out, err, timeout);
    if (status == -1) {
        *why = "timed out under the leak tool";
        return 1;
    }
#ifdef __APPLE__
    Buf both = {0};
    buf_add(&both, out->data ? out->data : "", out->len);
    buf_add(&both, err->data ? err->data : "", err->len);
    for (size_t i = 0; i < both.len; i++)
        if (!both.data[i])
            both.data[i] = ' ';
    regex_t    re;
    regmatch_t m[2];
    int        leaks = -1;
    if (!regcomp(&re, "([0-9]+) leaks? for [0-9]+ total leaked bytes",
                 REG_EXTENDED)) {
        if (!regexec(&re, both.data, 2, m, 0))
            leaks = atoi(both.data + m[1].rm_so);
        regfree(&re);
    }
    free(both.data);
    if (leaks < 0) {
        *why = "leak tool error (no leaks report)";
        return 1;
    }
    if (leaks) {
        *why = "memory leak";
        return 1;
    }
#else
    if (WIFEXITED(status) && WEXITSTATUS(status) == 99) {
        *why = err->data && strstr(err->data, "lost in loss record")
                   ? "memory leak"
                   : "valgrind error (not a leak)";
        return 1;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        *why = "leak tool error (valgrind not runnable)";
        return 1;
    }
#endif
    return 0;
}

static int has_sanitizer_report(const Buf *b) {
    static const char *const marks[] = {
        "ERROR: AddressSanitizer", "ERROR: LeakSanitizer", ": runtime error: "};
    for (size_t i = 0; i < sizeof(marks) / sizeof(*marks); i++)
        if (b->len && memmem(b->data, b->len, marks[i], strlen(marks[i])))
            return 1;
    return 0;
}

int main(int argc, char **argv) {
    int timeout = 600, native = 0, leaks = 0, asan = 0, suite = 0, a = 1;
#ifdef __linux__
    prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
    setenv("CCCC_NO_CONFIG", "1", 1); // a developer's ~/.cccc.toml must not leak in
    if (a < argc && !strcmp(argv[a], "--lint"))
        return lint(argv + a + 1, argc - a - 1);
    for (;;) {
        if (a + 1 < argc && !strcmp(argv[a], "--timeout")) {
            timeout  = atoi(argv[a + 1]);
            a       += 2;
        } else if (a < argc && !strcmp(argv[a], "--native")) {
            native = 1;
            a++;
        } else if (a < argc && !strcmp(argv[a], "--leaks")) {
            leaks = 1;
            a++;
        } else if (a < argc && !strcmp(argv[a], "--asan")) {
            asan = 1;
            a++;
        } else if (a < argc && !strcmp(argv[a], "--suite")) {
            suite = 1;
            a++;
        } else {
            break;
        }
    }
    if (argc - a != 2)
        die("usage: testcheck [--timeout SECS] [--native | --leaks | --asan] "
            "[--suite] <cccc> <test.c> | --lint <test.c>...");
    if (asan) // --leaks looks for leaks
        setenv("ASAN_OPTIONS",
               "detect_leaks=0:detect_stack_use_after_return=1", 0);
    if (native + leaks + asan > 1)
        die("testcheck: --native, --leaks and --asan are exclusive");
    const char *cccc = argv[a], *file = argv[a + 1];

    Header      h = {0};
    parse_header(&h, file);
    if (suite && !h.nflags) {
        h.flags[h.nflags++] = strdup("--testing");
        h.testing           = 1;
    }
    if (leaks && h.leaks_skip) {
        printf("SKIP %s: %s\n", file, h.leaks_skip);
        return 0;
    }
    if (asan && h.asan_skip) {
        printf("SKIP %s: %s\n", file, h.asan_skip);
        return 0;
    }

    for (int i = 0; i < h.nenv; i++) {
        char *eq = strchr(h.env[i], '=');
        *eq      = '\0';
        setenv(h.env[i], eq + 1, 1);
    }
    if (!native && h.vm_skip) {
        printf("SKIP %s: %s\n", file, h.vm_skip);
        return 0;
    }

    if (native) {
        const char *skip =
            h.native_skip ? h.native_skip
            : h.native_gcc_macos_skip && native_cc_is_gcc_on_macos()
                ? h.native_gcc_macos_skip
            : h.compile_error ? "expects a compile error"
            : h.drives_output ? "picks its own output mode"
                              : NULL;
        if (skip) {
            printf("SKIP %s: %s\n", file, skip);
            return 0;
        }
    }
    // Outside --testing, a native test is built to `bin` and then run.
    int  build_bin = native && !h.testing;
    char bin[1024] = "";
    if (build_bin) {
        const char *tmp = getenv("TMPDIR");
        snprintf(bin, sizeof(bin), "%s/testcheck-XXXXXX",
                 tmp && *tmp ? tmp : "/tmp");
        int fd = mkstemp(bin);
        if (fd < 0)
            die("mkstemp: %s", strerror(errno));
        close(fd);
    }

    char *args[MAX_ARGS * 2 + 8];
    int   n   = 0;
    args[n++] = (char *)cccc;
    if (!build_bin) {
        const char *sub = subcommand_for(&h);
        if (sub)
            args[n++] = (char *)sub;
    }
    if (h.testing && !build_bin)
        args[n++] = "--testing";
    // The embedded headers resolve without it.
    if (!native && !h.no_include_dir)
        args[n++] = "-I./include";
    for (int i = 0; i < h.nflags; i++) {
        const char *to;
        if (build_bin) {
            if (!vm_only_flag(h.flags[i]))
                args[n++] = h.flags[i];
        } else if (replaced_flag(h.flags[i], &to)) {
            if (to)
                args[n++] = (char *)to;
        } else {
            args[n++] = h.flags[i];
        }
    }
    if (native && h.testing && !build_bin)
        args[n++] = "--native";
    if (build_bin) {
        args[n++] = "-o";
        args[n++] = bin;
    }
    args[n++] = (char *)file;
    for (int i = 0; i < h.nbuild_words; i++)
        args[n++] = h.build_words[i];
    // The host cc words only mean something to a native build.
    if (h.ncc_words && (build_bin || (native && h.testing) ||
                        (!h.testing && !subcommand_for(&h)))) {
        args[n++] = "--";
        for (int i = 0; i < h.ncc_words; i++)
            args[n++] = h.cc_words[i];
    } else if (h.nrun_args && !build_bin) {
        args[n++] = "--";
        for (int i = 0; i < h.nrun_args; i++)
            args[n++] = h.run_args[i];
    }
    args[n] = NULL;

    char *run[MAX_ARGS + 2];
    int   m  = 0;
    run[m++] = bin;
    for (int i = 0; i < h.nrun_args; i++)
        run[m++] = h.run_args[i];
    run[m]          = NULL;

    Buf         out = {0}, err = {0};
    const char *why     = NULL;
    time_t      start   = time(NULL);
    int         status  = run_capture(args, &out, &err, timeout);
    int         ran_bin = 0;
    if (build_bin && status != -1) {
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            why = "native compile failed";
        } else {
            long left = timeout - (long)(time(NULL) - start);
            status    = left > 0 ? run_capture(run, &out, &err, (int)left) : -1;
            ran_bin   = 1;
        }
    }
    if (build_bin)
        unlink(bin);

    int code = 0;
    if (why) {
        code = WIFEXITED(status) ? WEXITSTATUS(status) : 0;
    } else if (status == -1) {
        why = "timed out";
    } else if (WIFSIGNALED(status)) {
        why  = "killed by a signal";
        code = 128 + WTERMSIG(status);
    } else {
        code = WEXITSTATUS(status);
        if (h.compile_error) {
            Buf both = {0};
            buf_add(&both, out.data ? out.data : "", out.len);
            buf_add(&both, err.data ? err.data : "", err.len);
            if (code == 0 || !has_diagnostic(both.data))
                why = "expected a compile error";
            free(both.data);
        } else if (h.runtime_error) {
            if (code != 255)
                why = "expected a runtime error (exit 255)";
        } else if (!pass_rule(&h, code)) {
            why = h.testing ? "test run failed" : "expected exit 42";
        }
    }
    if (asan && status != -1 &&
        (has_sanitizer_report(&out) || has_sanitizer_report(&err)))
        why = "sanitizer report";
    if (!why && !check_patterns(&h, &out, &err, file))
        why = "";
    if (!why && h.testing && !check_failure_lines(&h, &out, &err, file))
        why = "";
    if (!why && h.host_cc_check && !native) {
        char       *cc = getenv("CC");
        char        src[1024], *cargv[MAX_ARGS + 8];
        const char *tmp = getenv("TMPDIR");
        snprintf(src, sizeof(src), "%s/testcheck-cc-XXXXXX.c",
                 tmp && *tmp ? tmp : "/tmp");
        int fd = mkstemps(src, 2);
        if (fd < 0)
            die("mkstemps: %s", strerror(errno));
        if (write(fd, out.data ? out.data : "", out.len) < 0)
            die("write: %s", strerror(errno));
        close(fd);
        int k      = 0;
        cargv[k++] = cc && *cc ? cc : "cc";
        cargv[k++] = "-c";
        cargv[k++] = "-o";
        cargv[k++] = "/dev/null";
        for (int i = 0; i < h.nhost_cc; i++)
            cargv[k++] = h.host_cc[i];
        cargv[k++] = src;
        cargv[k]   = NULL;
        Buf cout_ = {0}, cerr_ = {0};
        int cstat = run_capture(cargv, &cout_, &cerr_, timeout);
        unlink(src);
        if (cstat == -1 || !WIFEXITED(cstat) || WEXITSTATUS(cstat) != 0) {
            why = "the host compiler rejected the output";
            out = cout_;
            err = cerr_;
        }
    }
    if (!why && leaks && !h.compile_error) {
        Buf lout = {0}, lerr = {0};
        if (leak_pass(&h, args, timeout, &why, &lout, &lerr)) {
            if (h.expect_leak && !strcmp(why, "memory leak")) {
                why = NULL;
            } else {
                out = lout;
                err = lerr;
            }
        }
    }
    if (why) {
        if (*why)
            fprintf(stderr, "FAIL %s: %s (exit %d)\n", file, why, code);
        fprintf(stderr, "command:");
        for (int i = 0; args[i]; i++)
            fprintf(stderr, " %s", args[i]);
        if (ran_bin)
            for (int i = 0; run[i]; i++)
                fprintf(stderr, "%s %s", i ? "" : " &&", run[i]);
        fputc('\n', stderr);
        print_tail("stdout", &out);
        print_tail("stderr", &err);
        return 1;
    }
    return 0;
}
