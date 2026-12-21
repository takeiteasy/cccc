// CCCC_FLAGS: --comptime-allow=fs,process
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <spawn.h>
#include <time.h>
#include <unistd.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    int ok = 0;

    char cwd[1024];
    ok += getcwd(cwd, sizeof cwd) != NULL && cwd[0] == '/';

    struct stat st;
    ok += stat("/", &st) == 0 && S_ISDIR(st.st_mode);

    DIR *d = opendir("/");
    ok += d != NULL && readdir(d) != NULL;
    if (d)
        closedir(d);

    FILE *p = popen("echo comptime", "r");
    char  line[32] = {0};
    ok += p != NULL && fgets(line, sizeof line, p) != NULL &&
          strcmp(line, "comptime\n") == 0;
    if (p)
        pclose(p);

    pid_t pid;
    char *argv[] = {"sh", "-c", "exit 5", NULL};
    char *envp[] = {"PATH=/usr/bin:/bin", NULL};
    int   status = 0;
    ok += posix_spawnp(&pid, "sh", NULL, NULL, argv, envp) == 0 &&
          waitpid(pid, &status, 0) == pid && WIFEXITED(status) &&
          WEXITSTATUS(status) == 5;

    struct timespec ts;
    ok += clock_gettime(CLOCK_MONOTONIC, &ts) == 0;
    ok += getpid() > 0;
    return ok;
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(probe() == 7 ? 42 : probe())));
}

gen();

int main(void) {
    return result();
}
