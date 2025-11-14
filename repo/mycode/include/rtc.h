#ifndef RTC_H
#define RTC_H

#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

extern struct tm *out_tm;
extern time_t *out_epoch;

/* Initialise RTC module (no heavy network work) */
int rtc_init(void);

/* Force immediate sync: queries NTP & timezone-by-IP and sets CLOCK_REALTIME.
 * Returns 0 on success, negative otherwise.
 */
int rtc_sync_now(void);

/* Get current calendar time (local) in struct tm (thread-safe snapshot).
 * Returns 0 on success, negative on error.
 */
int rtc_get_time(struct tm *out_tm, time_t *out_epoch);

#ifdef __cplusplus
}
#endif

#endif /* RTC_H */