# POSIX Headers

Bundled headers declare POSIX functions; the calls reach the host's libc. In the VM they go through the [FFI](ffi.md), and a native build calls the host directly.

```c
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
    int fd = open("out.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    write(fd, "hello\n", 6);
    close(fd);
    return 0;
}
```

## Headers

| Header | Provides |
|---|---|
| `<unistd.h>` | `read`, `write`, `close`, `lseek`, `pipe`, `dup`, `dup2`, `access`, `unlink`, `chdir`, `getcwd`, `getpid`, `sleep`, `usleep`, `exec*`, `_exit`, `sysconf`, `STDIN_FILENO`, `R_OK`, `_SC_*`, ... |
| `<fcntl.h>` | `open`, `openat`, `creat`, `fcntl`, `struct flock`, `O_*`, `F_*`, `AT_*` |
| `<sys/stat.h>` | `struct stat`, `stat`, `fstat`, `lstat`, `mkdir`, `chmod`, `umask`, `S_IS*`, `S_I*` |
| `<dirent.h>` | `DIR`, `struct dirent`, `opendir`, `readdir`, `closedir`, `rewinddir`, `scandir`, `alphasort`, `DT_*` |
| `<sys/wait.h>` | `wait`, `waitpid`, `WNOHANG`, `WIFEXITED`, `WEXITSTATUS`, ... |
| `<spawn.h>` | `posix_spawn`, `posix_spawnp`, spawn attributes and file actions |
| `<ftw.h>` | `ftw`, `nftw`, `struct FTW`, `FTW_*` |
| `<glob.h>` | `glob`, `globfree`, `glob_t`, `GLOB_*` |
| `<search.h>` | `tsearch`, `tfind`, `tdelete`, `twalk`, `lfind`, `lsearch`, `VISIT` |
| `<pthread.h>`, `<sched.h>` | POSIX threads; see [threading-pthread.md](threading-pthread.md) |
| `<sys/types.h>` | `pid_t`, `off_t`, `mode_t`, `ssize_t`, `uid_t`, ... |

The C23 headers also declare the POSIX functions that belong to them:

| Header | Adds |
|---|---|
| `<stdio.h>` | `getline`, `getdelim` (the buffer is yours to `free`), `popen`, `pclose`, `fileno`, `fdopen` |
| `<stdlib.h>` | `setenv`, `unsetenv`, `mkstemp`, `mkdtemp`, `realpath` |
| `<string.h>` | `strtok_r`, `strnlen` |
| `<time.h>` | `clock_gettime`, `clock_getres`, `nanosleep`, `CLOCK_*` |
| `<errno.h>` | the POSIX `E*` codes |
| `<limits.h>` | `PATH_MAX`, `NAME_MAX`, `PIPE_BUF` |

A header is added when something needs it.

## Values and layouts

Constants (`O_*`, `E*`, `S_I*`, `_SC_*`, `CLOCK_*`, ...) take the host's values, and so do the sizes of opaque types such as `posix_spawnattr_t` and `pthread_mutex_t`. A constant the host lacks is undefined, so using it is a compile error.

The `struct` layouts (`struct stat`, `struct dirent`, `struct flock`) and the scalar types (`off_t`, `ino_t`, ...) are written out per platform.[^layout]

## Callbacks

`nftw`, `ftw`, `scandir`, `glob`, `tsearch`, `twalk` and `lfind` call your functions back, as other [FFI callbacks](ffi-callbacks.md) do:

```c
static int visit(const char *path, const struct stat *sb, int flag, struct FTW *w) {
    puts(path);
    return 0;
}

nftw(".", visit, 8, FTW_PHYS);
```

`scandir` returns memory you `free`.

## Running

| Mode | Calls |
|---|---|
| `cccc run`, `--testing` | Host libc through the FFI; `--ffi-allow`, `--ffi-deny`, `-fno-ffi` and `--sandbox` apply |
| Native build | The host's own headers and libc |
| `cccc repl` | Same calls and `extern` libc data once a POSIX header is included |
| Comptime code | Same calls, with the [capability classes](comptime-policy.md): `fs` for files and directories, `process` for processes, the environment and the clock sleep |

A call that blocks in the host (`read` on a pipe, `waitpid`, `nanosleep`) leaves the program's other threads running.

## Not supported

| | |
|---|---|
| `qsort_r` | Not declared |
| `fork` | `posix_spawn` starts a process. A `fork` you declare yourself reaches the host like any libc name; `--ffi-deny=fork` blocks it |
| `sigaction` handlers, async signal delivery | Only the C signals in `<signal.h>` |
| Sockets, `poll`, `termios`, `mmap` | No header yet |

[^layout]: The host's value for each is compared with the bundled header's by `tests/smoke/posix_layout.sh`, on macOS arm64 and Linux arm64 and x86_64.
