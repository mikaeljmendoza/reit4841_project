#ifndef SERVO_THREAD_H
#define SERVO_THREAD_H

#include <zephyr/kernel.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Start the servo thread. Call this from main() */
void thread_servo_entry(void);

#ifdef __cplusplus
}
#endif

#endif /* SERVO_THREAD_H */
