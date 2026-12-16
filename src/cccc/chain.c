// Command chaining: `cccc test x.c build -j8` runs `cccc test x.c`, then
// `cccc build -j8`, and stops at the first non-zero status.

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "config.h"
#include "internal.h"

static volatile pid_t running;

static void forward_signal(int sig) {
    if (running > 0)
        kill(running, sig);
}

// True when argv[i] is an option whose value is the next word.
bool cccc_option_takes_value(const char *w) {
    if (!strcmp(w, "-include"))
        return true;
    if (w[0] != '-' || !w[1] || !strcmp(w, "--"))
        return false;
    if (w[1] == '-') {
        if (strchr(w, '='))
            return false;
        for (const struct option *o = cccc_long_options; o->name; o++)
            if (!strcmp(o->name, w + 2))
                return o->has_arg == required_argument;
        return false;
    }
    for (const char *c = w + 1; *c; c++) {
        const char *at = strchr(cccc_optstring, *c);
        if (!at || *c == ':')
            return false;
        if (at[1] == ':' && at[2] != ':')
            return c[1] == 0; // -I dir takes the next word; -Idir does not
        if (at[1] == ':')
            return false;
    }
    return false;
}

// A project command is a bare word; a path or a file name is never one, which
// keeps an ordinary `cccc test x.c` from loading the config here.
static bool is_bare_word(const char *w) {
    return w[0] != '-' && !strpbrk(w, "./");
}

static bool is_chain_word(const char *w) {
    return cccc_is_subcommand(w) || (is_bare_word(w) && cccc_config_is_command(w));
}

// Runs one segment as a child of this executable.
static int run_segment(const char *self, const char **words, int n) {
    const char **av = malloc(sizeof *av * (size_t)(n + 2));
    if (!av)
        return 1;
    av[0] = self;
    for (int i = 0; i < n; i++)
        av[i + 1] = words[i];
    av[n + 1] = NULL;
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "error: chain: fork: %s\n", strerror(errno));
        free(av);
        return 1;
    }
    if (pid == 0) {
        execv(self, (char *const *)av);
        fprintf(stderr, "error: chain: cannot run %s: %s\n", self,
                strerror(errno));
        _exit(127);
    }
    free(av);
    running = pid;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        ;
    running = 0;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
}

int cccc_chain_run(int argc, const char **argv) {
    if (argc < 3 || argv[1][0] == '-' ||
        !(cccc_is_subcommand(argv[1]) ||
          (is_bare_word(argv[1]) && cccc_config_is_command(argv[1]))))
        return -1;

    int starts[64];
    int nstarts = 0;
    starts[nstarts++] = 1;
    bool terminal = !strcmp(argv[1], "build");
    for (int i = 2; i < argc && !terminal; i++) {
        const char *w = argv[i];
        if (!strcmp(w, "--"))
            break;
        if (cccc_option_takes_value(w)) {
            i++;
            continue;
        }
        if (is_chain_word(w) && nstarts < 64) {
            starts[nstarts++] = i;
            terminal          = !strcmp(w, "build");
        }
    }
    if (nstarts == 1)
        return -1;

    char self[4096];
    if (!cccc_self_path(self, sizeof self)) {
        fprintf(stderr, "error: chain: cannot find the cccc executable\n");
        return 1;
    }
    struct sigaction ign = {.sa_handler = SIG_IGN};
    struct sigaction fwd = {.sa_handler = forward_signal};
    sigaction(SIGINT, &ign, NULL);
    sigaction(SIGQUIT, &ign, NULL);
    sigaction(SIGTERM, &fwd, NULL);
    sigaction(SIGHUP, &fwd, NULL);

    for (int s = 0; s < nstarts; s++) {
        int end = s + 1 < nstarts ? starts[s + 1] : argc;
        int rc  = run_segment(self, argv + starts[s], end - starts[s]);
        if (rc)
            return rc;
    }
    return 0;
}
