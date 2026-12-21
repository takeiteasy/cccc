# The bundled POSIX headers agree with the host's: type widths, struct layouts,
# constants and macro results are the same from one probe compiled by the host
# and run by cccc.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)

consts="
O_RDONLY O_WRONLY O_RDWR O_ACCMODE O_CREAT O_EXCL O_NOCTTY O_TRUNC O_APPEND
O_NONBLOCK O_SYNC O_DSYNC O_CLOEXEC O_DIRECTORY O_NOFOLLOW
F_DUPFD F_GETFD F_SETFD F_GETFL F_SETFL F_GETLK F_SETLK F_SETLKW F_RDLCK
F_WRLCK F_UNLCK FD_CLOEXEC AT_FDCWD AT_SYMLINK_NOFOLLOW AT_REMOVEDIR
S_IFMT S_IFSOCK S_IFLNK S_IFREG S_IFBLK S_IFDIR S_IFCHR S_IFIFO S_ISUID
S_ISGID S_ISVTX S_IRWXU S_IRUSR S_IWUSR S_IXUSR S_IRWXG S_IRGRP S_IWGRP
S_IXGRP S_IRWXO S_IROTH S_IWOTH S_IXOTH
R_OK W_OK X_OK F_OK STDIN_FILENO STDOUT_FILENO STDERR_FILENO
_SC_ARG_MAX _SC_CHILD_MAX _SC_CLK_TCK _SC_NGROUPS_MAX _SC_OPEN_MAX
_SC_PAGESIZE _SC_NPROCESSORS_CONF _SC_NPROCESSORS_ONLN
_PC_LINK_MAX _PC_NAME_MAX _PC_PATH_MAX _PC_PIPE_BUF
WNOHANG WUNTRACED
CLOCK_REALTIME CLOCK_MONOTONIC CLOCK_PROCESS_CPUTIME_ID CLOCK_THREAD_CPUTIME_ID
FTW_F FTW_D FTW_DNR FTW_DP FTW_NS FTW_SL FTW_SLN FTW_PHYS FTW_MOUNT FTW_DEPTH FTW_CHDIR
GLOB_APPEND GLOB_DOOFFS GLOB_ERR GLOB_MARK GLOB_NOCHECK GLOB_NOSORT GLOB_NOESCAPE GLOB_NOSPACE GLOB_ABORTED GLOB_NOMATCH
DT_UNKNOWN DT_FIFO DT_CHR DT_DIR DT_BLK DT_REG DT_LNK DT_SOCK
POSIX_SPAWN_RESETIDS POSIX_SPAWN_SETPGROUP POSIX_SPAWN_SETSIGDEF
POSIX_SPAWN_SETSIGMASK PATH_MAX NAME_MAX PIPE_BUF
E2BIG EACCES EADDRINUSE EAGAIN EBADF EBUSY ECHILD ECONNREFUSED EEXIST EINTR
EINVAL EIO EISDIR EMFILE ENOENT ENOMEM ENOSPC ENOTDIR ENOTEMPTY EPERM EPIPE
ERANGE ETIMEDOUT EWOULDBLOCK EXDEV EILSEQ
"

{
    cat <<'C'
#ifdef __linux__
#define _DEFAULT_SOURCE 1
#define _XOPEN_SOURCE 700
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <glob.h>
#include <limits.h>
#include <search.h>
#include <spawn.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SZ(t) printf("sizeof(" #t ") %zu\n", sizeof(t))
#define AL(t) printf("alignof(" #t ") %zu\n", _Alignof(t))
#define SG(t) printf("signed(" #t ") %d\n", (t)-1 < 0)
#define OFF(t, m) printf("offsetof(" #t "." #m ") %zu\n", offsetof(t, m))
#define V(c) printf(#c " %lld\n", (long long)(c))

int main(void) {
    SZ(dev_t); SZ(ino_t); SZ(mode_t); SZ(nlink_t); SZ(uid_t); SZ(gid_t);
    SZ(off_t); SZ(pid_t); SZ(blkcnt_t); SZ(blksize_t); SZ(ssize_t);
    SZ(clockid_t); SZ(useconds_t); SZ(id_t);
    SG(dev_t); SG(ino_t); SG(mode_t); SG(nlink_t); SG(uid_t); SG(gid_t);
    SG(off_t); SG(pid_t); SG(blkcnt_t); SG(blksize_t); SG(ssize_t);
    SZ(struct stat); AL(struct stat);
    OFF(struct stat, st_dev); OFF(struct stat, st_ino); OFF(struct stat, st_mode);
    OFF(struct stat, st_nlink); OFF(struct stat, st_uid); OFF(struct stat, st_gid);
    OFF(struct stat, st_rdev); OFF(struct stat, st_size);
    OFF(struct stat, st_blksize); OFF(struct stat, st_blocks);
    SZ(struct dirent);
    OFF(struct dirent, d_ino); OFF(struct dirent, d_reclen);
    OFF(struct dirent, d_type); OFF(struct dirent, d_name);
    SZ(struct flock);
    OFF(struct flock, l_type); OFF(struct flock, l_whence);
    OFF(struct flock, l_start); OFF(struct flock, l_len); OFF(struct flock, l_pid);
    SZ(struct timespec);
    SZ(struct FTW); OFF(struct FTW, base); OFF(struct FTW, level);
    SZ(glob_t); AL(glob_t);
    OFF(glob_t, gl_pathc); OFF(glob_t, gl_pathv); OFF(glob_t, gl_offs);
    OFF(glob_t, gl_flags);
    V(preorder); V(postorder); V(endorder); V(leaf);
    SZ(posix_spawnattr_t); AL(posix_spawnattr_t);
    SZ(posix_spawn_file_actions_t); AL(posix_spawn_file_actions_t);
C
    for n in $consts; do
        printf '#ifdef %s\n    V(%s);\n#else\n    printf("%s missing\\n");\n#endif\n' "$n" "$n" "$n"
    done
    cat <<'C'
    {
        struct stat st;
        int fd = open("probe.txt", O_WRONLY | O_CREAT | O_TRUNC, 0640);
        write(fd, "twelve bytes", 12);
        close(fd);
        stat("probe.txt", &st);
        printf("stat size %lld mode %o nlink %lld blksize>0 %d mtime>0 %d\n",
               (long long)st.st_size, (unsigned)(st.st_mode & 07777),
               (long long)st.st_nlink, st.st_blksize > 0, st.st_mtime > 0);
        mkdir("probe.d", 0700);
        close(creat("probe.d/a", 0600));
        close(creat("probe.d/bb", 0600));
        DIR *d = opendir("probe.d");
        int  n = 0, names = 0;
        for (struct dirent *e; (e = readdir(d));) {
            if (e->d_name[0] == '.')
                continue;
            n += e->d_type == DT_REG;
            names += (int)strlen(e->d_name);
        }
        closedir(d);
        printf("dir regular %d name bytes %d\n", n, names);
    }
    {
        static const char *scripts[] = {"exit 3", "kill -9 $$", "exit 0"};
        for (int i = 0; i < 3; i++) {
            pid_t pid;
            char *argv[] = {"sh", "-c", (char *)scripts[i], NULL};
            char *envp[] = {NULL};
            int   rc = posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, envp);
            int   status = 0;
            waitpid(pid, &status, 0);
            printf("spawn rc %d exited %d code %d signaled %d sig %d\n", rc,
                   WIFEXITED(status) != 0, WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                   WIFSIGNALED(status) != 0, WIFSIGNALED(status) ? WTERMSIG(status) : -1);
        }
    }
    return 0;
}
C
} >probe.c

mkdir host guest
(cd host && "$cc" -w -o probe ../probe.c && ./probe >../host.txt) ||
    fail "the host probe failed"
(cd guest && "$CCCC" run ../probe.c >../guest.txt 2>../err.txt) || {
    cat err.txt >&2
    fail "the cccc probe failed"
}

if ! diff host.txt guest.txt >diff.txt; then
    cat diff.txt >&2
    fail "bundled POSIX headers differ from the host's"
fi
[ "$(wc -l <guest.txt)" -gt 100 ] || fail "the probe printed too little"
