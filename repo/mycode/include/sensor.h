#ifndef SENSOR_H
#define SENSOR_H

void thread_sensor_entry(void);

extern float sensorData[3];
extern bool sensorTransmit;

#endif