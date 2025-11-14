/*
 * @file src/main.c
 * @brief Starting all application threads
 */
#include <unistd.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <stdio.h>

#include "wifi.h"
#include "sensor.h"
#include "servo.h"
#include "sockets.h"

LOG_MODULE_REGISTER(soil_respiration, LOG_LEVEL_DBG);

#define WIFI_STACK_SIZE     4096
#define WIFI_PRIORITY       1

#define SENSOR_STACK_SIZE   2048
#define SENSOR_PRIORITY     1

#define SERVO_STACK_SIZE  2048
#define SERVO_PRIORITY     1

#define SOCKETS_STACK_SIZE  2048
#define SOCKETS_PRIORITY     1

K_THREAD_DEFINE(wifi_tid, WIFI_STACK_SIZE,
    thread_wifi_entry, NULL, NULL, NULL,
    WIFI_PRIORITY, 0, 100);

K_THREAD_DEFINE(sensor_tid, SENSOR_STACK_SIZE,
    thread_sensor_entry, NULL, NULL, NULL,
    SENSOR_PRIORITY, 0, 100);

// K_THREAD_DEFINE(servo_tid, SERVO_STACK_SIZE,
//     thread_servo_entry, NULL, NULL, NULL,
//     SERVO_PRIORITY, 0, 100);

K_THREAD_DEFINE(sockets_tid, SOCKETS_STACK_SIZE,
    thread_http_entry, NULL, NULL, NULL,
    SOCKETS_PRIORITY, 0, 100);


int main(void) {
    k_thread_start(wifi_tid);
    k_thread_start(sensor_tid);
    // k_thread_start(servo_tid);
    k_thread_start(sockets_tid);
    

    return 0;
}