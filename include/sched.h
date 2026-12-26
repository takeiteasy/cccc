/* sched.h - yielding and scheduling parameters */

#ifndef __SCHED_H
#define __SCHED_H

#ifdef _WIN32
#error "<sched.h> needs a POSIX host"
#endif

#include "time.h"

struct sched_param {
    int sched_priority;
#ifdef __APPLE__
    char __opaque[4];
#endif
};

#define SCHED_OTHER __CCCC_SCHED_OTHER__
#define SCHED_FIFO __CCCC_SCHED_FIFO__
#define SCHED_RR __CCCC_SCHED_RR__

extern int sched_yield(void);
extern int sched_get_priority_max(int policy);
extern int sched_get_priority_min(int policy);

#endif /* __SCHED_H */
