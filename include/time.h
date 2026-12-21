/* time.h - time functions for CCCC C compiler */

#ifndef __TIME_H
#define __TIME_H

#include "stddef.h"

typedef long clock_t;
typedef long time_t;

#define CLOCKS_PER_SEC 1000000

/* `_STRUCT_TIMESPEC` is the real guard both glibc */
/* (bits/types/struct_timespec.h, whose own comment says "Include guard */
/* matches what <linux/time.h> uses") and macOS */
/* (sys/_types/_timespec.h) wrap their own `struct timespec` definition in. */
/* This file is otherwise fully self-contained (unlike-style */
/* fenv.h/stdio.h, it does NOT hand off to the host's own <time.h> -- */
/* giving the whole file a hand-off was tried and reverted: it dragged in */
/* each platform's real <time.h>, which pulls in far more than struct */
/* timespec alone -- e.g. macOS's real clockid_t collides with the plain */
/* `typedef int clockid_t;` -- a collision with no narrow fix). But a */
/* native compile of any <threads.h> user replays the real host */
/* <pthread.h> (src/shims/threads/includes.c), whose */
/* own internal chain independently reaches the real `struct timespec` */
/* definition too (confirmed: glibc via bits/types/struct_timespec.h, both */
/* on macOS and Linux this file's own copy is found FIRST via -I./include, */
/* since -I is searched for every #include in the TU regardless of which */
/* header issues it) -- a hard "redefinition of 'timespec'" error. Defining */
/* the same guard macro right after this definition makes both platforms' */
/* real headers see it as already provided and skip their own (equivalent) */
/* redefinition, without needing to hand off this entire header. */
#define _STRUCT_TIMESPEC struct timespec
struct timespec {
    time_t tv_sec;
    long   tv_nsec;
};

#define TIME_UTC 1

struct tm {
    int   tm_sec;
    int   tm_min;
    int   tm_hour;
    int   tm_mday;
    int   tm_mon;
    int   tm_year;
    int   tm_wday;
    int   tm_yday;
    int   tm_isdst;
    /* The host's mktime, timegm and localtime_r write these two members of
       their struct tm, so the guest struct keeps the room. */
    long        __tm_gmtoff;
    const char *__tm_zone;
};

extern clock_t clock(void);
extern double difftime(time_t time1, time_t time0);
extern time_t mktime(struct tm *timeptr);
extern time_t timegm(struct tm *timeptr);
extern time_t time(time_t *t);
extern int timespec_get(struct timespec *ts, int base);
/* extern int timespec_getres(struct timespec *ts, int base); */
extern char *asctime(const struct tm *tm); /* deprecated */
extern char *ctime(const time_t *timer);   /* deprecated */
extern struct tm *gmtime(const time_t *timer);
extern struct tm *gmtime_r(const time_t *timer, struct tm *result);
extern struct tm *localtime(const time_t *timer);
extern struct tm *localtime_r(const time_t *timer, struct tm *result);
extern size_t strftime(char *s, size_t maxsize, const char *format,
                       const struct tm *timeptr);

/* POSIX clocks; the calls reach host libc. */
#include "sys/types.h"
#pragma cccc link("c")
#ifdef __CCCC_CLOCK_REALTIME__
#define CLOCK_REALTIME __CCCC_CLOCK_REALTIME__
#endif
#ifdef __CCCC_CLOCK_MONOTONIC__
#define CLOCK_MONOTONIC __CCCC_CLOCK_MONOTONIC__
#endif
#ifdef __CCCC_CLOCK_PROCESS_CPUTIME_ID__
#define CLOCK_PROCESS_CPUTIME_ID __CCCC_CLOCK_PROCESS_CPUTIME_ID__
#endif
#ifdef __CCCC_CLOCK_THREAD_CPUTIME_ID__
#define CLOCK_THREAD_CPUTIME_ID __CCCC_CLOCK_THREAD_CPUTIME_ID__
#endif

extern int clock_gettime(clockid_t clock_id, struct timespec *tp);
extern int clock_getres(clockid_t clock_id, struct timespec *res);
extern int nanosleep(const struct timespec *req, struct timespec *rem);

#endif /* __TIME_H */
