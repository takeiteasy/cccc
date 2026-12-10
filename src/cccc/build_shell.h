/* build_shell.h -- the POSIX-like shell behind RunCustom build steps.

   Behaviour worth knowing:
     - A command allowlist (`cmd_allowlist`, filled by
       `shell_ctx_allowlist_cmd()`) limits which commands may run.
     - Commands report their real exit codes through command_execute /
       eval_commandtail / eval_sequence / eval_redirection / eval_pipeline /
       ast_exec. die() still calls exit(EXIT_FAILURE) on OOM or an open
       failure, which ends the whole process instead of failing one step.
     - eval_pipeline() forks every stage before waiting on any of them
       (`defer_wait`/`deferred_pids`/`deferred_pid_count` in shell_ctx), so a
       payload larger than a pipe buffer does not deadlock.
     - shell_builtin_func_t returns an `int` exit status. Builtins honour a
       stage's redirect/pipe fds: a forked subshell inside a pipeline, a
       temporary dup2 of the shell's own std fds otherwise.
     - A `cmd &` job stays in the shell's process group (so a group kill
       reaches it) and is waited for before the shell returns; its status is
       ignored.
     - eval_pipeline() sets FD_CLOEXEC on every pipe it creates, so a forked
       stage does not inherit unrelated pipe ends across exec(): in
       `producer | head` the producer sees EOF/SIGPIPE when `head` exits.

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
 along with this program.  If not, see <https://www.gnu.org/licenses/>. */

/*!
 @header build_shell.h
 @brief Bourne-like shell for build steps; implemented in build_shell.c
*/

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _POSIX_VERSION
#include <unistd.h>
#include <fnmatch.h>
#include <glob.h>
#include <sys/wait.h>
#endif

#ifndef BUILD_SHELL_H
#define BUILD_SHELL_H
#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <wchar.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>

#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <processthreadsapi.h>
#include <synchapi.h>
#else
/* POSIX headers */
#include <unistd.h>
#include <fcntl.h>
#endif

/* Return codes for shell(): non-negative values are child exit codes.
 * Negative values are library error codes.
 */
#define SHELL_OK           0
#define SHELL_ERR_GENERIC  -1
#define SHELL_ERR_TOKENIZE -2
#define SHELL_ERR_EVAL     -3
#define SHELL_ERR_PIPE     -4
#define SHELL_ERR_FORK     -5
#define SHELL_ERR_READ     -6
#define SHELL_ERR_PERM     -7

typedef void (*shell_stream_cb_t)(const char *data, size_t len, void *userdata);

typedef struct shell_io {
    /* I/O capture and streaming control structure */
    char  *out; /* captured stdout (NUL-terminated) */
    size_t out_len;
    char  *err; /* captured stderr (NUL-terminated) */
    size_t err_len;

    /* Input to be written to child's STDIN before closing it. */
    const char *in;
    size_t      in_len;

    /* Streaming callbacks. */
    shell_stream_cb_t out_cb;
    shell_stream_cb_t err_cb;
    void             *userdata;
} shell_io;

/* CCCC patch (#1325): returns an exit status (0 = success), not void, so a
 * builtin's real result reaches command_execute() instead of a hardcoded 0. */
typedef int (*shell_builtin_func_t)(int argc, char **argv);

typedef struct shell_builtin_entry {
    char                       *name;
    shell_builtin_func_t        func;
    struct shell_builtin_entry *next;
} shell_builtin_entry_t;

/* #1322: cap on how many pipeline stages eval_pipeline() can defer waiting
 * on at once (see shell_ctx.deferred_pids below). Kept outside the struct
 * body so a future re-vendor of this file against the upstream original
 * diffs cleanly on the struct itself. */
#define SHELL_MAX_DEFERRED_PIDS 64

typedef struct shell_ctx {
    /* Configuration */
    bool builtin_only; /* If true, only builtins are executed */

    /* Lists */
    shell_builtin_entry_t *builtins; /* Linked list of builtins */
    char **cmd_blacklist; /* NULL-terminated array of forbidden commands */
    char *
        *cmd_allowlist;   /* NULL-terminated allowlist; if non-NULL & non-empty,
                             only listed commands may execute (builtins exempt) */
    char **path_blacklist; /* NULL-terminated array of forbidden paths
                              (read/write/exec) */

    /* Internal Execution State */
    int input_fd;
    int output_fd;
    int bg;

    /* #1322: pipeline concurrency. When set, command_execute() records a
     * forked stage's pid instead of waiting on it immediately, so
     * eval_pipeline() can fork every stage before waiting on any of them
     * (fixing the sequential fork+wait deadlock on payloads bigger than a
     * pipe buffer). Saved/restored (not set/cleared) around a pipeline,
     * since `$(...)` command substitution re-enters the shell with this
     * same ctx. */
    bool  defer_wait;
    pid_t deferred_pids[SHELL_MAX_DEFERRED_PIDS];
    int   deferred_pid_count;

    /* `cmd &` jobs stay in the caller's process group and are reaped before
     * the shell returns. */
    pid_t *bg_pids;
    int    bg_pid_count;
    int    bg_pid_cap;

    void *userdata; /* For custom use in builtins */
} shell_ctx;

/*!
 @function shell_ctx_create
 @return A new shell context with default settings (standard builtins enabled).
 */
shell_ctx *shell_ctx_create(void);

/*!
 @function shell_ctx_destroy
 @param ctx The context to destroy.
 */
void shell_ctx_destroy(shell_ctx *ctx);

/*!
 @function shell_ctx_add_builtin
 @brief Register a builtin command. Overrides existing builtins with the same
 name. The callback returns an exit status (0 = success); it is honoured
 for redirects and pipes just like an external command.
 */
void shell_ctx_add_builtin(shell_ctx *ctx, const char *name,
                           shell_builtin_func_t func);

/*!
 @function shell_ctx_blacklist_cmd
 @brief Add a command name to the blacklist (e.g., "rm").
 */
void shell_ctx_blacklist_cmd(shell_ctx *ctx, const char *cmd);

/*!
 @function shell_ctx_allowlist_cmd
 @brief Add a command name to the allowlist.  When the allowlist is non-empty
 only listed external commands may be executed; shell builtins are always
 permitted.
 */
void shell_ctx_allowlist_cmd(shell_ctx *ctx, const char *cmd);

/*!
 @function shell_ctx_blacklist_path
 @brief Add a path to the blacklist (preventing redirection or execution).
 */
void shell_ctx_blacklist_path(shell_ctx *ctx, const char *path);

/*!
 @function shell_set_default_ctx
 @brief Sets the global default context used by `shell()`.
 @param ctx The context to use. If NULL, `shell()` creates a temporary context
 per call.
 */
void shell_set_default_ctx(shell_ctx *ctx);

/*!
 @function shell_with_ctx
 @brief Execute command using a specific context.
 */
int shell_with_ctx(const char *cmd, shell_io *io, shell_ctx *ctx);

/*!
 @function shell
 @brief Execute command using the default context.
 */
int shell(const char *cmd, shell_io *io);

/*!
 @function shell_fmt
 @brief Format and execute command using the default context.
 */
int shell_fmt(shell_io *io, const char *fmt, ...);

#ifdef __cplusplus
}
#endif
#endif // BUILD_SHELL_H
