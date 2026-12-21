// CCCC_FLAGS: --testing
// The bundled POSIX headers: calls reach host libc, in the VM and natively.

#include <cccc/testing.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <threads.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

static char dir[PATH_MAX];

static void make_dir(void) {
    snprintf(dir, sizeof dir, "/tmp/cccc_posix_XXXXXX");
    AssertTrue(mkdtemp(dir) != NULL);
}

static void path_in(char *out, size_t cap, const char *name) {
    snprintf(out, cap, "%s/%s", dir, name);
}

[[cccc::test]]
void file_round_trip(void) {
    make_dir();
    char path[PATH_MAX];
    path_in(path, sizeof path, "data");

    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    AssertTrue(fd > 2);
    AssertEq(write(fd, "hello world", 11), 11);
    AssertEq(lseek(fd, 6, SEEK_SET), 6);
    char buf[16] = {0};
    AssertEq(read(fd, buf, 5), 5);
    AssertEq(strcmp(buf, "world"), 0);

    struct stat st;
    AssertEq(fstat(fd, &st), 0);
    AssertEq(st.st_size, 11);
    AssertTrue(S_ISREG(st.st_mode));
    AssertEq(st.st_mode & 0777, 0600);
    AssertEq(close(fd), 0);

    AssertEq(stat(dir, &st), 0);
    AssertTrue(S_ISDIR(st.st_mode));
    AssertEq(access(path, R_OK | W_OK), 0);
    AssertEq(unlink(path), 0);
    AssertEq(access(path, F_OK), -1);
    AssertEq(rmdir(dir), 0);
}

[[cccc::test]]
void errno_codes(void) {
    errno = 0;
    AssertEq(close(-1), -1);
    AssertEq(errno, EBADF);
    errno = 0;
    AssertEq(open("/nonexistent/file", O_RDONLY), -1);
    AssertEq(errno, ENOENT);
    errno = 0;
    AssertEq(mkdir("/", 0700), -1);
    AssertEq(errno, EEXIST);
}

[[cccc::test]]
void directory_listing(void) {
    make_dir();
    char path[PATH_MAX];
    for (int i = 0; i < 3; i++) {
        char name[8];
        snprintf(name, sizeof name, "f%d", i);
        path_in(path, sizeof path, name);
        int fd = creat(path, 0600);
        AssertTrue(fd > 2);
        close(fd);
    }
    path_in(path, sizeof path, "sub");
    AssertEq(mkdir(path, 0700), 0);

    DIR *d = opendir(dir);
    AssertTrue(d != NULL);
    int files = 0, dirs = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.')
            continue;
        files += e->d_type == DT_REG;
        dirs  += e->d_type == DT_DIR;
    }
    AssertEq(closedir(d), 0);
    AssertEq(files, 3);
    AssertEq(dirs, 1);

    for (int i = 0; i < 3; i++) {
        char name[8];
        snprintf(name, sizeof name, "f%d", i);
        path_in(path, sizeof path, name);
        unlink(path);
    }
    path_in(path, sizeof path, "sub");
    rmdir(path);
    rmdir(dir);
}

[[cccc::test]]
void spawn_with_a_pipe(void) {
    int fds[2];
    AssertEq(pipe(fds), 0);

    posix_spawn_file_actions_t actions;
    AssertEq(posix_spawn_file_actions_init(&actions), 0);
    AssertEq(posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO),
             0);
    AssertEq(posix_spawn_file_actions_addclose(&actions, fds[0]), 0);

    pid_t pid;
    char *argv[] = {"echo", "from the child", NULL};
    AssertEq(posix_spawnp(&pid, "echo", &actions, NULL, argv, environ), 0);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);

    char    out[64] = {0};
    ssize_t n       = read(fds[0], out, sizeof out - 1);
    close(fds[0]);
    AssertGt(n, 0);
    AssertEq(strcmp(out, "from the child\n"), 0);

    int status = 0;
    AssertEq(waitpid(pid, &status, 0), pid);
    AssertTrue(WIFEXITED(status));
    AssertEq(WEXITSTATUS(status), 0);
}

[[cccc::test]]
void exit_status(void) {
    pid_t pid;
    char *argv[] = {"sh", "-c", "exit 7", NULL};
    AssertEq(posix_spawnp(&pid, "sh", NULL, NULL, argv, environ), 0);
    int status = 0;
    AssertEq(waitpid(pid, &status, 0), pid);
    AssertTrue(WIFEXITED(status));
    AssertEq(WEXITSTATUS(status), 7);
}

[[cccc::test]]
void streams(void) {
    FILE *p = popen("echo from popen", "r");
    AssertTrue(p != NULL);
    char line[64] = {0};
    AssertTrue(fgets(line, sizeof line, p) != NULL);
    AssertEq(strcmp(line, "from popen\n"), 0);
    AssertEq(pclose(p), 0);

    make_dir();
    char path[PATH_MAX];
    path_in(path, sizeof path, "lines");
    FILE *f = fopen(path, "w");
    AssertTrue(f != NULL);
    fputs("one\ntwo\n", f);
    fclose(f);

    f = fopen(path, "r");
    char  *text = NULL;
    size_t cap  = 0;
    AssertEq(getline(&text, &cap, f), 4);
    AssertEq(strcmp(text, "one\n"), 0);
    AssertEq(getline(&text, &cap, f), 4);
    AssertEq(getline(&text, &cap, f), -1);
    free(text);
    AssertTrue(fileno(f) > 2);
    fclose(f);

    // A buffer the program allocated, too small for the line.
    path_in(path, sizeof path, "long");
    f = fopen(path, "w");
    for (int i = 0; i < 300; i++)
        fputc('x', f);
    fputc('\n', f);
    fclose(f);
    f           = fopen(path, "r");
    cap         = 8;
    char *small = malloc(cap);
    AssertEq(getline(&small, &cap, f), 301);
    AssertGt(cap, 301);
    AssertEq(small[300], '\n');
    free(small);
    fclose(f);
    unlink(path);
    path_in(path, sizeof path, "lines");

    int fd = open(path, O_RDONLY);
    FILE *g = fdopen(fd, "r");
    AssertTrue(g != NULL);
    AssertEq(fgetc(g), 'o');
    fclose(g);

    unlink(path);
    rmdir(dir);
}

[[cccc::test]]
void environment_and_strings(void) {
    AssertEq(setenv("CCCC_POSIX_TEST", "one", 1), 0);
    AssertEq(strcmp(getenv("CCCC_POSIX_TEST"), "one"), 0);
    AssertEq(setenv("CCCC_POSIX_TEST", "two", 0), 0);
    AssertEq(strcmp(getenv("CCCC_POSIX_TEST"), "one"), 0);
    AssertEq(unsetenv("CCCC_POSIX_TEST"), 0);
    AssertTrue(getenv("CCCC_POSIX_TEST") == NULL);

    char  text[] = "a,b,,c";
    char *save   = NULL;
    char *parts[4];
    int   n = 0;
    for (char *t = strtok_r(text, ",", &save); t; t = strtok_r(NULL, ",", &save))
        parts[n++] = t;
    AssertEq(n, 3);
    AssertEq(strcmp(parts[2], "c"), 0);

    AssertEq(strnlen("abcdef", 3), 3);
    AssertEq(strnlen("ab", 10), 2);

    char resolved[PATH_MAX];
    AssertTrue(realpath(".", resolved) != NULL);
    AssertEq(resolved[0], '/');
}

[[cccc::test]]
void clocks(void) {
    struct timespec a, b;
    AssertEq(clock_gettime(CLOCK_MONOTONIC, &a), 0);
    struct timespec nap = {0, 2000000};
    AssertEq(nanosleep(&nap, NULL), 0);
    AssertEq(clock_gettime(CLOCK_MONOTONIC, &b), 0);
    long long ns = (b.tv_sec - a.tv_sec) * 1000000000LL + (b.tv_nsec - a.tv_nsec);
    AssertGe(ns, 1000000);

    struct timespec real;
    AssertEq(clock_gettime(CLOCK_REALTIME, &real), 0);
    AssertGt(real.tv_sec, 1700000000);
    AssertGt(getpid(), 0);
}

static int pipe_fds[2];

static int delayed_writer(void *arg) {
    (void)arg;
    struct timespec nap = {0, 50000000};
    thrd_sleep(&nap, NULL);
    return write(pipe_fds[1], "x", 1) == 1 ? 0 : 1;
}

// A call that blocks in the host leaves the other threads running.
[[cccc::test(timeout = 20000)]]
void blocking_read_lets_other_threads_run(void) {
    AssertEq(pipe(pipe_fds), 0);
    thrd_t t;
    AssertEq(thrd_create(&t, delayed_writer, NULL), thrd_success);
    char c = 0;
    AssertEq(read(pipe_fds[0], &c, 1), 1);
    AssertEq(c, 'x');
    int rc = -1;
    AssertEq(thrd_join(t, &rc), thrd_success);
    AssertEq(rc, 0);
    close(pipe_fds[0]);
    close(pipe_fds[1]);
}
