#define _GNU_SOURCE
#include "rtc.h"
#include <zephyr/logging/log.h>
#include <zephyr/kernel.h>

#include <zephyr/net/socket.h>
#include <zephyr/net/net_if.h>

#include <time.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>

LOG_MODULE_REGISTER(rtc, LOG_LEVEL_INF);

/* NTP constants */
#define NTP_TIMESTAMP_DELTA 2208988800UL
#define NTP_PORT 123
#define NTP_DEFAULT_SERVER "pool.ntp.org"
#define NTP_TIMEOUT_MS 3000

/* WorldTime API */
#define WORLD_TIME_HOST "worldtimeapi.org"
#define WORLD_TIME_PATH "/api/ip"
#define HTTP_PORT 80
#define HTTP_TIMEOUT_MS 5000

/* Internal helper: query NTP server and return unix epoch (UTC) in *epoch */
static int sntp_get_utc_time(const char *server, time_t *epoch_out)
{
    int rc = 0;
    int sock = -1;
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    rc = getaddrinfo(server, "123", &hints, &res);
    if (rc != 0 || res == NULL) {
        LOG_ERR("NTP getaddrinfo failed for %s: %d", server, rc);
        if (res) freeaddrinfo(res);
        return -EIO;
    }

    sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0) {
        LOG_ERR("NTP socket create failed: %d", -errno);
        freeaddrinfo(res);
        return -errno;
    }

    /* Build NTP request packet (48 bytes) */
    uint8_t packet[48] = {0};
    packet[0] = 0x1B; /* LI=0, VN=3 (or 4 ok), Mode=3 (client) */

    /* Set recv timeout */
    struct timeval tv;
    tv.tv_sec = (NTP_TIMEOUT_MS / 1000);
    tv.tv_usec = (NTP_TIMEOUT_MS % 1000) * 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    if (sendto(sock, packet, sizeof(packet), 0, res->ai_addr, res->ai_addrlen) < 0) {
        LOG_ERR("NTP sendto failed: %d", -errno);
        close(sock);
        freeaddrinfo(res);
        return -errno;
    }

    /* Receive response */
    uint8_t buf[512];
    ssize_t len = recv(sock, buf, sizeof(buf), 0);
    if (len < 0) {
        LOG_ERR("NTP recv failed: %d", -errno);
        close(sock);
        freeaddrinfo(res);
        return -errno;
    } else if (len < 48) {
        LOG_ERR("NTP short packet (%d bytes)", (int)len);
        close(sock);
        freeaddrinfo(res);
        return -EIO;
    }

    /* Transmit timestamp starts at byte 40 (Big-endian) */
    uint32_t tx_secs = (buf[40] << 24) | (buf[41] << 16) | (buf[42] << 8) | buf[43];
    /* uint32_t tx_frac = (buf[44] << 24) | ... (not used) */

    time_t tx_time = (time_t)(tx_secs - NTP_TIMESTAMP_DELTA);
    *epoch_out = tx_time;

    close(sock);
    freeaddrinfo(res);

    LOG_INF("SNTP: got UTC epoch: %lld", (long long)tx_time);
    return 0;
}

/* Minimal HTTP GET to worldtimeapi.org/api/ip — parse "utc_offset": "+HH:MM" */
static int http_get_utc_offset_seconds(int *offset_sec_out)
{
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    int rc = getaddrinfo(WORLD_TIME_HOST, "80", &hints, &res);
    if (rc != 0 || res == NULL) {
        LOG_ERR("worldtimeapi getaddrinfo failed: %d", rc);
        if (res) freeaddrinfo(res);
        return -EIO;
    }

    int sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock < 0) {
        LOG_ERR("worldtimeapi socket fail: %d", -errno);
        freeaddrinfo(res);
        return -errno;
    }

    struct sockaddr_in *addr4 = (struct sockaddr_in *)res->ai_addr;
    addr4->sin_port = htons(HTTP_PORT);

    /* connect */
    if (connect(sock, (struct sockaddr *)res->ai_addr, res->ai_addrlen) < 0) {
        LOG_ERR("worldtimeapi connect fail: %d", -errno);
        close(sock);
        freeaddrinfo(res);
        return -errno;
    }

    freeaddrinfo(res);

    /* send GET request */
    char req[256];
    int n = snprintk(req, sizeof(req),
                     "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
                     WORLD_TIME_PATH, WORLD_TIME_HOST);
    if (n <= 0) {
        close(sock);
        return -EINVAL;
    }

    if (send(sock, req, n, 0) < 0) {
        LOG_ERR("worldtimeapi send failed: %d", -errno);
        close(sock);
        return -errno;
    }

    /* Read response into buffer (may be large but worldtimeapi reply is small) */
    char buf[2048];
    ssize_t received = 0;
    ssize_t r;
    int header_done = 0;
    char *body = NULL;
    size_t body_len = 0;
    while ((r = recv(sock, buf + received, sizeof(buf) - received - 1, 0)) > 0) {
        received += r;
        if (!header_done) {
            char *hdr_end = strstr(buf, "\r\n\r\n");
            if (hdr_end) {
                header_done = 1;
                body = hdr_end + 4;
                body_len = received - (body - buf);
                /* for simplicity, break here and parse the body (worldtime reply fits) */
                break;
            }
        }
        if (received >= (ssize_t)sizeof(buf) - 1) {
            break;
        }
    }
    if (r < 0) {
        LOG_ERR("worldtimeapi recv error: %d", -errno);
        close(sock);
        return -errno;
    }
    buf[received] = '\0';
    close(sock);

    if (!body) {
        LOG_ERR("No HTTP body from worldtimeapi");
        return -EIO;
    }

    /* Find the "utc_offset" field, example: "utc_offset":"+10:00" */
    char *p = strstr(body, "\"utc_offset\"");
    if (!p) {
        LOG_ERR("utc_offset not found in worldtimeapi response");
        return -ENOENT;
    }

    /* find the ':' after the key */
    p = strchr(p, ':');
    if (!p) {
        return -EIO;
    }
    /* find the opening quote */
    p = strchr(p, '"');
    if (!p) return -EIO;
    p++; /* skip quote */
    /* utc_offset string begins at p, format +HH:MM or -HH:MM */
    char offbuf[8] = {0};
    int i = 0;
    while (i < (int)sizeof(offbuf) - 1 && *p && *p != '"') {
        offbuf[i++] = *p++;
    }
    offbuf[i] = '\0';

    /* parse +HH:MM */
    if (strlen(offbuf) < 5) {
        LOG_ERR("utc_offset too short: %s", offbuf);
        return -EIO;
    }
    int sign = (offbuf[0] == '-') ? -1 : 1;
    int hh = atoi(offbuf + 1);
    int mm = atoi(offbuf + 4);
    int offset_seconds = sign * (hh * 3600 + mm * 60);
    LOG_INF("Parsed utc_offset '%s' -> %d seconds", offbuf, offset_seconds);

    *offset_sec_out = offset_seconds;
    return 0;
}

/* Set the POSIX system clock to given epoch seconds (local epoch) */
static int set_system_time(time_t epoch_sec)
{
    struct timespec ts;
    ts.tv_sec = epoch_sec;
    ts.tv_nsec = 0;

    int rc = clock_settime(CLOCK_REALTIME, &ts);
    if (rc) {
        LOG_ERR("clock_settime failed: %d", errno);
        return -errno;
    }
    LOG_INF("System time set to epoch %lld", (long long)epoch_sec);
    return 0;
}

/* Public API functions */

int rtc_init(void)
{
    /* Nothing heavy to do here — you could restore persisted epoch from flash here. */
    LOG_INF("RTC module initialised");
    return 0;
}

/* One-shot sync: SNTP (UTC) + worldtime offset (local) -> set CLOCK_REALTIME */
int rtc_sync_now(void)
{
    int rc;
    time_t utc_epoch = 0;
    int offset_seconds = 0;

    rc = sntp_get_utc_time(NTP_DEFAULT_SERVER, &utc_epoch);
    if (rc != 0) {
        LOG_ERR("SNTP failed: %d", rc);
        return rc;
    }

    rc = http_get_utc_offset_seconds(&offset_seconds);
    if (rc != 0) {
        LOG_WRN("worldtime offset lookup failed (%d) — falling back to UTC (no offset)", rc);
        offset_seconds = 0;
    }

    time_t local_epoch = utc_epoch + offset_seconds;
    rc = set_system_time(local_epoch);
    if (rc != 0) {
        LOG_ERR("set_system_time failed: %d", rc);
        return rc;
    }

    LOG_INF("RTC sync: UTC %lld + offset %d -> local %lld",
            (long long)utc_epoch, offset_seconds, (long long)local_epoch);

    return 0;
}

/* Read time: returns local time (according to CLOCK_REALTIME) */
int rtc_get_time(struct tm *out_tm, time_t *out_epoch)
{
    if (!out_tm && !out_epoch) {
        return -EINVAL;
    }

    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) < 0) {
        LOG_ERR("clock_gettime failed: %d", errno);
        return -errno;
    }

    if (out_epoch) *out_epoch = ts.tv_sec;
    if (out_tm) {
        time_t t = ts.tv_sec;
        struct tm tmp;
        /* Use localtime_r to get broken-down time in local timezone */
        localtime_r(&t, &tmp);
        *out_tm = tmp;
    }

    return 0;
}
