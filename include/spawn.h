/* spawn.h - posix_spawn; calls reach host libc.
 *
 * The attribute and file-action objects are host-sized byte blocks (derived
 * when cccc is built), so the host's init/destroy functions fill them. */

#ifndef __SPAWN_H
#define __SPAWN_H

#ifdef _WIN32
#error "<spawn.h> needs a POSIX host"
#endif

#include "sys/types.h"

#pragma cccc link("c")

typedef struct {
    _Alignas(__CCCC_ALIGNOF_POSIX_SPAWNATTR_T__)
    char __opaque[__CCCC_SIZEOF_POSIX_SPAWNATTR_T__];
} posix_spawnattr_t;

typedef struct {
    _Alignas(__CCCC_ALIGNOF_POSIX_SPAWN_FILE_ACTIONS_T__)
    char __opaque[__CCCC_SIZEOF_POSIX_SPAWN_FILE_ACTIONS_T__];
} posix_spawn_file_actions_t;

#ifdef __CCCC_POSIX_SPAWN_RESETIDS__
#define POSIX_SPAWN_RESETIDS __CCCC_POSIX_SPAWN_RESETIDS__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETPGROUP__
#define POSIX_SPAWN_SETPGROUP __CCCC_POSIX_SPAWN_SETPGROUP__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETSIGDEF__
#define POSIX_SPAWN_SETSIGDEF __CCCC_POSIX_SPAWN_SETSIGDEF__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETSIGMASK__
#define POSIX_SPAWN_SETSIGMASK __CCCC_POSIX_SPAWN_SETSIGMASK__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETSCHEDPARAM__
#define POSIX_SPAWN_SETSCHEDPARAM __CCCC_POSIX_SPAWN_SETSCHEDPARAM__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETSCHEDULER__
#define POSIX_SPAWN_SETSCHEDULER __CCCC_POSIX_SPAWN_SETSCHEDULER__
#endif
#ifdef __CCCC_POSIX_SPAWN_SETEXEC__
#define POSIX_SPAWN_SETEXEC __CCCC_POSIX_SPAWN_SETEXEC__
#endif
#ifdef __CCCC_POSIX_SPAWN_START_SUSPENDED__
#define POSIX_SPAWN_START_SUSPENDED __CCCC_POSIX_SPAWN_START_SUSPENDED__
#endif
#ifdef __CCCC_POSIX_SPAWN_CLOEXEC_DEFAULT__
#define POSIX_SPAWN_CLOEXEC_DEFAULT __CCCC_POSIX_SPAWN_CLOEXEC_DEFAULT__
#endif

extern int posix_spawn(pid_t *pid, const char *path,
                       const posix_spawn_file_actions_t *file_actions,
                       const posix_spawnattr_t *attrp, char *const argv[],
                       char *const envp[]);
extern int posix_spawnp(pid_t *pid, const char *file,
                        const posix_spawn_file_actions_t *file_actions,
                        const posix_spawnattr_t *attrp, char *const argv[],
                        char *const envp[]);

extern int posix_spawnattr_init(posix_spawnattr_t *attr);
extern int posix_spawnattr_destroy(posix_spawnattr_t *attr);
extern int posix_spawnattr_getflags(const posix_spawnattr_t *attr,
                                    short                   *flags);
extern int posix_spawnattr_setflags(posix_spawnattr_t *attr, short flags);
extern int posix_spawnattr_getpgroup(const posix_spawnattr_t *attr,
                                     pid_t                   *pgroup);
extern int posix_spawnattr_setpgroup(posix_spawnattr_t *attr, pid_t pgroup);

extern int
posix_spawn_file_actions_init(posix_spawn_file_actions_t *file_actions);
extern int
posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *file_actions);
extern int
posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *file_actions,
                                 int fildes, const char *path, int oflag,
                                 mode_t mode);
extern int
posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *file_actions,
                                  int                         fildes);
extern int
posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *file_actions,
                                 int fildes, int newfildes);

#endif /* __SPAWN_H */
