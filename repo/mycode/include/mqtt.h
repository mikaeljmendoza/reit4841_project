#ifndef MQTT_H
#define MQTT_H

int thread_mqtt_entry(void);

struct fota_JSON {
    const char *unit;
    const char  *value;
};

extern struct fota_JSON fotaResults;


#endif