/*
 * Real time clock on the ABC-bus (select code 55).
 *
 * Reading port 1 latches the host's current time and returns the
 * presence code; subsequent reads of port 0 return the eight bytes
 * YY YY mm dd HH MM SS FF, where FF is 1/50 seconds.
 */
#include <time.h>
#include <sys/time.h>

#include "z80.h"

static uchar bytes[8];
static int   ptr;

static void latch_time(void)
{
    struct timeval tv;
    const struct tm *tm;
    time_t t;

    gettimeofday(&tv, NULL);
    t = tv.tv_sec;
    tm = localtime(&t);

    bytes[0] = (uchar)(tm->tm_year / 100 + 19);
    bytes[1] = (uchar)(tm->tm_year % 100);
    bytes[2] = (uchar)(tm->tm_mon + 1);
    bytes[3] = (uchar)tm->tm_mday;
    bytes[4] = (uchar)tm->tm_hour;
    bytes[5] = (uchar)tm->tm_min;
    bytes[6] = (uchar)tm->tm_sec;
    bytes[7] = (uchar)(tv.tv_usec / 20000);
    ptr = 0;
}

int rtc_in(int port)
{
    uchar b;

    switch (port) {
    case 0:
        b = bytes[ptr];
        ptr = (ptr + 1) & 7;
        break;
    case 1:
        latch_time();
        b = 0xd2;                       /* Presence check */
        break;
    default:
        b = 0xff;
        break;
    }
    return b;
}
