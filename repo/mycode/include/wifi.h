#ifndef WIFI_H
#define WIFI_H

extern bool wifiConnected;
extern struct k_sem wifiSem;

/* Your thread entry used by K_THREAD_DEFINE in main.c */
void thread_wifi_entry(void);

#endif
