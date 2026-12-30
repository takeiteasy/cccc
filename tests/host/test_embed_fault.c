// Guest code that uses a bad pointer, through the public header.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cccc.h"

static int             failures;
static VirtualMachine *vm;

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

static const char program[] =
    "#include <pthread.h>\n#include <setjmp.h>\n#include <signal.h>\n"
    "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n"
    "#include <unistd.h>\n"
    "extern int host_inner(void), host_crash(void), send_signal(void);\n"
    "int one(void) { static int calls; return ++calls; }\n"
    "int get(int *p) {\n"
    "    return *p;\n" // line 11
    "}\n"
    "void put(int *p) { *p = 1; }\n"
    "struct big { char c[4096]; } big;\n"
    "void copy(struct big *p) { big = *p; }\n"
    "int jump(void) {\n"
    "    int (*f)(void) = (int (*)(void))0x7123456789a0; return f();\n"
    "}\n"
    "long length(char *s) { return strlen(s); }\n"
    "void copy_bytes(void *p) { memcpy(p, \"abcd\", 4); }\n"
    "void print(char *s) { printf(\"%s\\n\", s); }\n"
    "static int bad(const void *a, const void *b) { return *(int *)16; }\n"
    "void sort(void) { int v[] = {3, 1, 2}; qsort(v, 3, sizeof *v, bad); }\n"
    "int outer(void) { return host_inner() + 100; }\n"
    "int crash_in_host(void) { return host_crash(); }\n"
    "static void *worker(void *p) { return (void *)(long)get(p); }\n"
    "int in_thread(int *p) {\n"
    "    pthread_t t; void *r;\n"
    "    pthread_create(&t, 0, worker, p); pthread_join(t, &r);\n"
    "    return 5;\n"
    "}\n"
    "static jmp_buf jb;\n"
    "static int leave(const void *a, const void *b) { longjmp(jb, 7); }\n"
    "int jump_out(void) {\n"
    "    int v[] = {3, 1, 2}, r = setjmp(jb);\n"
    "    if (!r) qsort(v, 3, sizeof *v, leave);\n"
    "    return r;\n"
    "}\n"
    "static int caught;\n"
    "static void on_segv(int s) { caught = s; }\n"
    "int handle(void) {\n"
    "    signal(SIGSEGV, on_segv);\n"
    "    get((int *)16);\n"
    "    int c = caught != 0; caught = 0;\n"
    "    send_signal();\n"
    "    for (int i = 0; !caught && i < 1000; i++) usleep(1000);\n"
    "    c += caught == SIGSEGV;\n"
    "    signal(SIGSEGV, SIG_DFL);\n"
    "    return c;\n"
    "}\n"
    "void spin(void) { for (;;); }\n"
    "void send(void) { send_signal(); for (;;); }\n";

static long long call(const char *name, void *arg, long long *ret) {
    CcArgs args = {.nints = 1, .ints[0] = (long long)(intptr_t)arg};
    *ret        = 0;
    return cc_call(vm, name, &args, ret, NULL);
}

// The VM and the thread are as before a call that crashed.
static void check_alive(int line) {
    long long before = 0, ret = 0;
    int       n = 0;
    if (call("one", NULL, &before) || call("one", NULL, &ret) ||
        ret != before + 1 || *cc_fault_message(vm) || call("get", &n, &ret))
        fprintf(stderr, "FAIL line %d: not usable\n", line), failures++;
}

static void check_fault(int line, const char *name, void *arg,
                        const char *text) {
    long long ret;
    long long rc = call(name, arg, &ret);
    if (rc != -1 || !strstr(cc_fault_message(vm), "BAD MEMORY ACCESS") ||
        !strstr(cc_fault_message(vm), text)) {
        fprintf(stderr, "FAIL line %d: %s: %lld, %s\n", line, name, rc,
                cc_fault_message(vm));
        failures++;
    }
    check_alive(line);
}
#define FAULT(name, arg, text) check_fault(__LINE__, name, arg, text)

static long long inner_rc;
static bool      inner_text;
static long long host_inner(void) {
    CcArgs    args = {.nints = 1, .ints[0] = 16};
    long long ret  = 0;
    inner_rc       = cc_call(vm, "get", &args, &ret, NULL);
    inner_text     = strstr(cc_fault_message(vm), "BAD MEMORY") != NULL;
    return 5;
}

static volatile int *volatile nowhere = (int *)16;
static long long host_crash(void) { return *nowhere; }

static long long send_signal(void) { return kill(getpid(), SIGSEGV); }

static int crash_when_asked(VirtualMachine *v, void *user) {
    (void)v, (void)user;
    return *nowhere;
}

static void on_crash(int sig) {
    (void)sig;
    static const char text[] = "host handler\n";
    ssize_t n = write(STDERR_FILENO, text, sizeof text - 1);
    (void)n;
    _exit(77);
}

static void use_name(void) {
    long long r;
    call("print", (void *)nowhere, &r);
}
static void crash_in_host(void) {
    long long r;
    call("crash_in_host", NULL, &r);
}
static void crash_outside(void) {
    long long r;
    call("one", NULL, &r);
    host_crash();
}
static void sent(void) {
    long long r;
    call("send", NULL, &r);
}
static void *crash(void *p) {
    host_crash();
    return p;
}
static void crash_on_thread(void) {
    long long r;
    call("one", NULL, &r);
    pthread_t t;
    pthread_create(&t, NULL, crash, NULL);
    pthread_join(t, NULL);
}
static void on_alarm(int sig) { (void)sig; cc_interrupt(vm); }
static void crash_in_interrupt(void) {
    long long r;
    cc_set_interrupt_handler(vm, crash_when_asked, NULL);
    signal(SIGALRM, on_alarm);
    alarm(1);
    call("spin", NULL, &r);
}

// Runs `f` in a child, with or without a handler of the host's. Returns its
// status, and what it wrote to stderr in `err`.
static int in_child(void (*f)(void), bool handler, char *err, size_t size) {
    int fds[2];
    if (pipe(fds))
        exit(2);
    pid_t pid = fork();
    if (!pid) {
        dup2(fds[1], STDERR_FILENO);
        for (int s = 0; s < 2; s++)
            signal(s ? SIGBUS : SIGSEGV, handler ? on_crash : SIG_DFL);
        alarm(20);
        f();
        _exit(1);
    }
    close(fds[1]);
    size_t  len = 0;
    ssize_t n;
    while ((n = read(fds[0], err + len, size - 1 - len)) > 0)
        len += (size_t)n;
    err[len] = '\0';
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return status;
}

static bool crashed(int status) {
    return WIFSIGNALED(status) &&
           (WTERMSIG(status) == SIGSEGV || WTERMSIG(status) == SIGBUS);
}

int main(void) {
    vm = cc_new(CCCC_POINTER_CHECKS);
    cc_register_cfunc(vm, "host_inner", (void *)host_inner, 0, 0);
    cc_register_cfunc(vm, "host_crash", (void *)host_crash, 0, 0);
    cc_register_cfunc(vm, "send_signal", (void *)send_signal, 0, 0);
    if (cc_compile_string(vm, "fault.c", program)) {
        CcDiagnostic d;
        if (cc_get_diagnostic(vm, 0, &d))
            fprintf(stderr, "%d: %s\n", d.line, d.message);
        return 2;
    }

    // Before the first call here installs the handlers: a child has its own.
    char err[4096];
    static const struct {
        void (*run)(void);
        const char *says;
    } ends[] = {
        {use_name, "fault.c:21: error: signal"}, {crash_in_host, ""},
        {crash_outside, ""},                     {crash_on_thread, ""},
        {crash_in_interrupt, ""},                {sent, ""},
    };
    for (size_t i = 0; i < sizeof ends / sizeof *ends; i++) {
        int status = in_child(ends[i].run, false, err, sizeof err);
        if (!crashed(status) || !strstr(err, ends[i].says) ||
            (!*ends[i].says && *err))
            fprintf(stderr, "FAIL end %zu: %x, %s\n", i, status, err),
                failures++;
        status = in_child(ends[i].run, true, err, sizeof err);
        if (!WIFEXITED(status) || WEXITSTATUS(status) != 77 ||
            !strstr(err, "host handler") || !strstr(err, ends[i].says))
            fprintf(stderr, "FAIL handled end %zu: %x, %s\n", i, status, err),
                failures++;
    }

    FAULT("get", (void *)16, "Address:  0x10");
    FAULT("get", (void *)16, "fault.c:11");
    FAULT("put", (void *)16, "0x10");
    FAULT("copy", (void *)16, "Address");
    FAULT("length", (void *)16, "Function: strlen");
    FAULT("copy_bytes", (void *)16, "Function: memcpy");
    void *page = mmap(NULL, 65536, PROT_READ, MAP_PRIVATE | MAP_ANON, -1, 0);
    FAULT("put", page, "Address");
    long long ret;
    CHECK(call("get", page, &ret) == 0);
    CHECK(call("jump", NULL, &ret) == -1);
    check_alive(__LINE__);

    // In a function that a library function calls.
    CHECK(call("sort", NULL, &ret) == -1);
    CHECK(strstr(cc_fault_message(vm), "BAD MEMORY ACCESS"));
    check_alive(__LINE__);

    // Only the inner call ends.
    CHECK(call("outer", NULL, &ret) == 0 && ret == 105);
    CHECK(inner_rc == -1 && inner_text);
    check_alive(__LINE__);

    call("in_thread", (void *)16, &ret);
    CHECK(strstr(cc_fault_message(vm), "BAD MEMORY ACCESS"));
    check_alive(__LINE__);

    // A longjmp over a library function, after a crash.
    FAULT("get", (void *)16, "0x10");
    CHECK(call("jump_out", NULL, &ret) == 0 && ret == 7);
    FAULT("length", (void *)16, "strlen");

    CHECK(call("handle", NULL, &ret) == 0 && ret == 2);
    FAULT("get", (void *)16, "0x10");

    // A host's alternate signal stack stays usable.
    stack_t stack = {.ss_size = 65536, .ss_sp = malloc(65536)}, now;
    CHECK(sigaltstack(&stack, NULL) == 0);
    for (int i = 0; i < 2000; i++)
        call("get", (void *)16, &ret);
    check_alive(__LINE__);
    CHECK(sigaltstack(NULL, &now) == 0 && now.ss_flags == 0);

    cc_free(vm);
    if (!failures)
        printf("PASS\n");
    return failures != 0;
}
