#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <stdio.h>

#include "scd30_i2c.h"
#include "sensirion_common.h"
#include "sensor.h"
// #include "motor.h"

LOG_MODULE_REGISTER(soil_respiration_sensor);

float sensorData[3];
bool sensorTransmit = false;

static void log_measurements(float co2, float temp, float hum)
{
    int co2_whole = (int)co2;
    int co2_frac  = (int)((co2 - (float)co2_whole) * 100.0f + 0.5f);

    int t_whole = (int)temp;
    int t_frac  = (int)((temp - (float)t_whole) * 100.0f + 0.5f);

    int h_whole = (int)hum;
    int h_frac  = (int)((hum - (float)h_whole) * 100.0f + 0.5f);

    printk("measured co2: %d.%02d ppm, temp: %d.%02d C, hum: %d.%02d %%RH\n",
           co2_whole, co2_frac,
           t_whole, t_frac,
           h_whole, h_frac);
}

void thread_sensor_entry(void) {

    // variables
    uint16_t err;
    uint16_t dataReady, ver, addr;
    uint16_t intervalSeconds = 20;
    uint16_t timeout = 0;

    //i2c dev
    const struct device *i2cDev = DEVICE_DT_GET(DT_NODELABEL(i2c0));

    if (!device_is_ready(i2cDev)) {
		printk("I2C: Device is not ready.\r\n");
		return;
	}

    scd30_get_driver_version(&ver, i2cDev);
    printk("Device ready. Firmware Version: %d\r\n", ver);

    k_msleep(5000);
    if (scd30_set_measurement_interval(intervalSeconds, i2cDev) != NO_ERROR) {
        LOG_ERR("Failed to set interval time");
        return;
    }

    // start measurements
    if (scd30_start_periodic_measurement(0, i2cDev) != NO_ERROR) {
        LOG_ERR("Failed to start periodic measurement");
        return;
    }

    while(1) {
        scd30_get_data_ready(&dataReady, i2cDev);
 
            if (dataReady) {
                //get co2
                err = scd30_read_measurement(&sensorData[0], &sensorData[1], &sensorData[2], i2cDev);
                if (err != NO_ERROR) {
                    LOG_ERR("error reading measurement\r\n");
                } else {
                    log_measurements(sensorData[0], sensorData[1], sensorData[2]);
                }
            } else {
                k_msleep(5000);
            }
    }
}