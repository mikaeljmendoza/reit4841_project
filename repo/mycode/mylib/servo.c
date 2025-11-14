/*
 * servo_thread.c
 *
 * Zephyr thread that controls a small 9g/SG90-style servo using PWM.
 *
 * Requires a devicetree alias 'pwm_servo' (preferred) or 'servo' (fallback) to point
 * to the PWM controller + pin. Example alias name in DTS: aliases { pwm_servo = &pwm0; };
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(servo_thread, LOG_LEVEL_INF);

/* SG90 / generic small 9g servo typical values */
#define SERVO_PERIOD_USEC     20000U   /* 20 ms period */
#define SERVO_MIN_PULSE_USEC  500U     /* ~0.5 ms -> near 0° (device dependent) */
#define SERVO_MAX_PULSE_USEC  2400U    /* ~2.4 ms -> near 180° (device dependent) */

/* Safety: avoid hard mechanical stops */
#define SAFE_MIN_ANGLE        5U      /* reduce from 0 to protect mechanical stops */
#define SAFE_MAX_ANGLE       175U     /* reduce from 180 to protect mechanical stops */

/* Ramping parameters (smoother & lower inrush current) */
#define RAMP_STEP_ANGLE       1U     /* 1 degree per step */
#define RAMP_STEP_DELAY_MS    15U    /* 15 ms between small steps */

/* Devicetree alias: prefer pwm_servo, fallback to servo */
#if DT_NODE_HAS_STATUS(DT_ALIAS(pwm_servo), okay)
  #define SERVO_PWM_NODE DT_ALIAS(pwm_servo)
#elif DT_NODE_HAS_STATUS(DT_ALIAS(servo), okay)
  #define SERVO_PWM_NODE DT_ALIAS(servo)
#else
  #error "Unsupported board: pwm_servo or servo alias is not defined in devicetree"
#endif

static const struct pwm_dt_spec servo = PWM_DT_SPEC_GET(SERVO_PWM_NODE);

/* track current angle; -1 = unknown (not yet set) */
static int current_angle = -1;

/* Convert 0..180 degrees -> pulse width in microseconds (linear mapping) */
static uint32_t angle_to_pulse_us(uint8_t angle)
{
    if (angle > 180U) {
        angle = 180U;
    }
    uint32_t range = SERVO_MAX_PULSE_USEC - SERVO_MIN_PULSE_USEC;
    return SERVO_MIN_PULSE_USEC + ((uint32_t)angle * range) / 180U;
}

/* Set PWM and update current_angle on success */
static int pwm_set_angle_locked(uint8_t angle)
{
    uint32_t pulse = angle_to_pulse_us(angle);
    int ret = pwm_set_dt(&servo, PWM_USEC(SERVO_PERIOD_USEC), PWM_USEC(pulse));
    if (ret == 0) {
        current_angle = (int)angle;
        LOG_DBG("Set angle %d -> %u us", angle, (unsigned)pulse);
    } else {
        LOG_ERR("pwm_set_dt failed: %d (angle %d pulse %u)", ret, angle, (unsigned)pulse);
    }
    return ret;
}

/* Public API: request angle — clamps to SAFE_ limits and ramps safely */
int set_servo_angle(uint8_t angle)
{
    /* clamp to safe bounds */
    if (angle < SAFE_MIN_ANGLE) angle = SAFE_MIN_ANGLE;
    if (angle > SAFE_MAX_ANGLE) angle = SAFE_MAX_ANGLE;

    /* if we don't know current angle, just set immediately (coarse) */
    if (current_angle < 0) {
        return pwm_set_angle_locked(angle);
    }

    /* ramp from current_angle -> angle in small steps */
    int target = (int)angle;
    int src = current_angle;
    if (src == target) return 0;

    int step = (target > src) ? (int)RAMP_STEP_ANGLE : -(int)RAMP_STEP_ANGLE;
    int pos = src;

    while (pos != target) {
        int next = pos + step;
        /* ensure we don't overshoot */
        if ((step > 0 && next > target) || (step < 0 && next < target)) {
            next = target;
        }

        int ret = pwm_set_angle_locked((uint8_t)next);
        if (ret != 0) {
            /* on failure, abort ramp and return error */
            return ret;
        }

        pos = next;
        k_msleep(RAMP_STEP_DELAY_MS);
    }

    return 0;
}

/* Function was just used for testing */
static void diagnose_servo(void)
{
    const uint32_t test_pulses[] = { 1500U, 1000U, 2000U, 500U, 2400U }; /* center, 1ms, 2ms, 0.5ms, 2.4ms */
    size_t i;

    LOG_INF("Starting servo diagnostic sequence");
    for (i = 0; i < sizeof(test_pulses)/sizeof(test_pulses[0]); ++i) {
        uint32_t p = test_pulses[i];
        LOG_INF("Attempting pulse %u us", (unsigned)p);

        /* Use pwm_set_dt wrapper with explicit period then pulse (period first) */
        int rc = pwm_set_dt(&servo, PWM_USEC(SERVO_PERIOD_USEC), PWM_USEC(p));
        if (rc != 0) {
            LOG_ERR("pwm_set_dt returned %d for pulse %u", rc, (unsigned)p);
        } else {
            LOG_INF("pwm_set_dt OK for pulse %u", (unsigned)p);
        }

        /* wait to observe behaviour */
        k_msleep(1500);
    }

    /* turn off PWM (0 duty) to stop servo */
    (void)pwm_set_dt(&servo, PWM_USEC(SERVO_PERIOD_USEC), PWM_USEC(0));
    LOG_INF("Diagnostic sequence complete - PWM turned off");
}

/* Thread entry: initialize and run a safe test sweep */
void thread_servo_entry(void)
{
    if (!device_is_ready(servo.dev)) {
        LOG_ERR("PWM device not ready");
    } else {
        LOG_INF("Servo PWM device: %s", servo.dev->name);
        /* set to centre on startup so current_angle is known (avoids big jumps) */
        int rc = pwm_set_angle_locked(90);
        if (rc != 0) {
            LOG_WRN("Initial center set failed: %d", rc);
        } else {
            /* small delay to allow servo to reach centre before main loop */
            k_msleep(300);
        }
    }
}
