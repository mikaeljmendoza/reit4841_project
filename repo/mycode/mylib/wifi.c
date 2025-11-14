/**
 ************************************************************************
 * @file mylib/wifi.c
 * @author Michael Mendoza 47491630
 * @date 02/04/2025
 * @brief Contains source code for the wifi driver
 **********************************************************************
 * */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/init.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/net_mgmt.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <zephyr/logging/log.h>

#include "wifi.h"

LOG_MODULE_DECLARE(soil_respiration, LOG_LEVEL_DBG);

/* Home Wi-Fi*/
#define WIFI_SSID   "Despacito"
#define WIFI_PASS   "hazerwides18977"

/* Mobile Data */
#define WIFI_SSID_MOBILE    "Get Your Own Hotspot"
#define WIFI_PASS_MOBILE    "4C9FA66111"

struct k_sem wifiSem;
bool wifiConnected = false;

static struct net_mgmt_event_callback wifi_cb;

static void handle_wifi_connect_cb(struct net_mgmt_event_callback *cb) 
{
    const struct wifi_status *status = (const struct wifi_status *)cb->info;

    if (status->status)
    {
        LOG_ERR("WIFI - Connection request failed (%d)\n", status->status);
    }
    else
    {
        LOG_INF("Connected\n");
        k_sem_give(&wifiSem);
        wifiConnected = true;
    }
}

static void handle_wifi_disconnect_cb(struct net_mgmt_event_callback *cb) {

    const struct wifi_status *status = (const struct wifi_status *)cb->info;

    if (status->status)
    {
        printk("Disconnection request (%d)\n", status->status);
    }
    else
    {
        printk("Disconnected\n");
        k_sem_take(&wifiSem, K_NO_WAIT);
        wifiConnected = false;
    }
}

void wifi_status(void) {

    struct net_if *iFace = net_if_get_default();
    
    struct wifi_iface_status status = {0};

    if (net_mgmt(NET_REQUEST_WIFI_IFACE_STATUS, iFace, &status,	sizeof(struct wifi_iface_status)))
    {
        printk("WiFi Status Request Failed\n");
    }

    printk("\n");

    if (status.state >= WIFI_STATE_ASSOCIATED) {
        printk("SSID: %-32s\n", status.ssid);
        printk("Band: %s\n", wifi_band_txt(status.band));
        printk("Channel: %d\n", status.channel);
        printk("Security: %s\n", wifi_security_txt(status.security));
        printk("RSSI: %d\n", status.rssi);
    }
}

static void wifi_mgmt_event_handler(struct net_mgmt_event_callback *cb, uint32_t mgmt_event, struct net_if *iface) 
{
    switch (mgmt_event) {
        case NET_EVENT_WIFI_CONNECT_RESULT:
            handle_wifi_connect_cb(cb);
            break;

        case NET_EVENT_WIFI_DISCONNECT_RESULT:
            handle_wifi_disconnect_cb(cb);
            break;

        default:
            break;
    }
}

void wifi_connect(void) {

    struct net_if *iface = net_if_get_first_wifi();

    struct wifi_connect_req_params wifi_params = { 0 };

    wifi_params.ssid = WIFI_SSID;
    wifi_params.psk = WIFI_PASS;
    wifi_params.ssid_length = strlen(WIFI_SSID);
    wifi_params.psk_length = strlen(WIFI_PASS);
    wifi_params.channel = WIFI_CHANNEL_ANY;
    wifi_params.security = WIFI_SECURITY_TYPE_PSK;
    wifi_params.band = WIFI_FREQ_BAND_2_4_GHZ; 
    wifi_params.mfp = WIFI_MFP_OPTIONAL;

    printk("Connecting to SSID: %s\n", wifi_params.ssid);

    if (net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &wifi_params, sizeof(struct wifi_connect_req_params)))
    {
        printk("WiFi Connection Request Failed\n");
    } else {
        printk("Connection Requested...\r\n");
    }
}

void wifi_disconnect(void)
{
    struct net_if *iface = net_if_get_default();

    if (net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0))
    {
        printk("WiFi Disconnection Request Failed\n");
    }
}

void thread_wifi_entry(void) {
    
    printk("--START UP--\r\n");
    
    // simple_http_ota_init();

    //initialise semaphores
    k_sem_init(&wifiSem, 0, 1);

    //initialise callbacks
    net_mgmt_init_event_callback(&wifi_cb, wifi_mgmt_event_handler,
                                 NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT);

    net_mgmt_add_event_callback(&wifi_cb);

    //connect to network
    wifi_connect();
    k_sem_take(&wifiSem, K_FOREVER);

    printk("Ready...\n\n");
    wifi_status();
    while (1) {
        if (!wifiConnected) {
            wifi_connect();
            k_sem_take(&wifiSem, K_FOREVER);
            wifi_status();
        }
        
        
        k_msleep(1000);
    }

    k_sleep(K_SECONDS(15));

    wifi_disconnect();   
}
