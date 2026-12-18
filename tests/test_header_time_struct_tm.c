// struct tm keeps the room the host's mktime, timegm and localtime_r write.
#include <time.h>

int main(void) {
    if (sizeof(struct tm) != 56)
        return 1;
    struct tm t = {.tm_year = 100, .tm_mon = 0, .tm_mday = 1};
    time_t    s = timegm(&t);
    if (s != 946684800)
        return 2;
    struct tm back;
    if (!gmtime_r(&s, &back) || back.tm_year != 100 || back.tm_yday != 0)
        return 3;
    struct tm local = back;
    local.tm_isdst  = -1;
    if (mktime(&local) == (time_t)-1)
        return 4;
    return 42;
}
