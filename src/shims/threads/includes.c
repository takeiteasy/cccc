#include <pthread.h>
#include <time.h>
#include <errno.h>
#include <stdlib.h>
/* include/threads.h's status codes. */
#define __CCCC_THRD_BUSY     1
#define __CCCC_THRD_ERROR    2
#define __CCCC_THRD_NOMEM    3
#define __CCCC_THRD_TIMEDOUT 4
