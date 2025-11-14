// /* ota_http.c
//  *
//  * Minimal OTA-over-HTTP example for Zephyr using flash_img API & MCUboot.
//  *
//  * Note: for production use add TLS, retry logic, progress reporting and
//  * robust error handling.
//  */

// #include <zephyr/kernel.h>
// #include <zephyr/logging/log.h>
// LOG_MODULE_REGISTER(ota_http, LOG_LEVEL_INF);

// #include <zephyr/net/socket.h>
// #include <zephyr/net/http/client.h>
// #include <zephyr/net/net_if.h>
// #include <zephyr/net/net_mgmt.h>

// #include <zephyr/dfu/flash_img.h>
// #include <zephyr/dfu/mcuboot.h>
// #include <zephyr/sys/reboot.h>

// #define OTA_URL "http://192.168.1.100/firmware/app.img" /* change to your server URL */
// #define OTA_BUF_SIZE 1024

// static struct flash_img_context img_ctx;
// static struct http_client_request req;
// static struct http_response rsp;
// static bool download_in_progress = false;

// /* HTTP response body handler.
//  * Zephyr http client calls this with chunks of body data.
//  */
// static int http_body_cb(const struct http_response *response,
//                         const uint8_t *data, size_t data_len, void *user_data)
// {
//     ARG_UNUSED(response);
//     ARG_UNUSED(user_data);

//     if (data_len == 0) {
//         return 0;
//     }

//     int rc = flash_img_buffered_write(&img_ctx, data, data_len, false);
//     if (rc) {
//         LOG_ERR("flash_img_buffered_write failed: %d", rc);
//         return rc;
//     }

//     LOG_DBG("Wrote %zu bytes to upload slot (total written %zu)",
//             data_len, flash_img_bytes_written(&img_ctx));
//     return 0;
// }

// /* Called after HTTP transfer completes (status and whole-body delivered) */
// static void on_download_complete(int rc)
// {
//     if (rc == 0) {
//         /* flush the buffered write so partial block is written */
//         rc = flash_img_buffered_write(&img_ctx, NULL, 0, true);
//         if (rc) {
//             LOG_ERR("Finalizing flash write failed: %d", rc);
//             return;
//         }

//         LOG_INF("Download written to flash (%zu bytes). Requesting MCUboot upgrade...",
//                 flash_img_bytes_written(&img_ctx));

//         /* Request MCUboot to boot the new image (non-permanent test boot).
//          * Use boot_request_upgrade(BOOT_UPGRADE_TEST) for test unless you prefer permanent.
//          */
//         rc = boot_request_upgrade(BOOT_UPGRADE_TEST);
//         if (rc) {
//             LOG_ERR("boot_request_upgrade failed: %d", rc);
//             return;
//         }

//         LOG_INF("Upgrade requested. Rebooting...");
//         sys_reboot(SYS_REBOOT_COLD);
//     } else {
//         LOG_ERR("Download failed with code %d", rc);
//     }
// }

// /* A very small, synchronous HTTP GET using Zephyr's http client helper.
//  * For a production driver you'd want non-blocking, retries, TLS, resume, progress.
//  */
// static int http_download_firmware(const char *url)
// {
//     int rc;
//     struct sockaddr_in addr;
//     struct http_client_ctx http_ctx;
//     struct http_request req_info = {0};
//     struct http_response rsp_info = {0};

//     /* parse URL into host/path (very small helper) */
//     /* For simplicity this example assumes URL starts with "http://" */
//     const char *host = NULL;
//     const char *path = NULL;
//     char hostbuf[64];

//     if (strncmp(url, "http://", 7) == 0) {
//         host = url + 7;
//     } else {
//         LOG_ERR("Only http:// URLs supported in this example");
//         return -EINVAL;
//     }

//     /* split host and path */
//     const char *slash = strchr(host, '/');
//     if (slash) {
//         size_t hostlen = MIN(sizeof(hostbuf)-1, (size_t)(slash - host));
//         memcpy(hostbuf, host, hostlen);
//         hostbuf[hostlen] = '\0';
//         host = hostbuf;
//         path = slash;
//     } else {
//         strncpy(hostbuf, host, sizeof(hostbuf)-1);
//         hostbuf[sizeof(hostbuf)-1] = '\0';
//         host = hostbuf;
//         path = "/";
//     }

//     LOG_INF("Downloading from host='%s' path='%s'", host, path);

//     rc = net_addr_pton(AF_INET, host, &addr.sin_addr);
//     if (rc < 0) {
//         /* try DNS */
//         struct addrinfo hints = {0}, *res;
//         hints.ai_family = AF_INET;
//         rc = getaddrinfo(host, "80", &hints, &res);
//         if (rc != 0 || res == NULL) {
//             LOG_ERR("DNS lookup failed for %s", host);
//             return -EIO;
//         }
//         struct sockaddr_in *r = (struct sockaddr_in *)res->ai_addr;
//         addr.sin_addr = r->sin_addr;
//         freeaddrinfo(res);
//     }
//     addr.sin_family = AF_INET;
//     addr.sin_port = htons(80);

//     /* Initialize flash image context to the upload slot (image-1 / secondary) */
//     rc = flash_img_init(&img_ctx);
//     if (rc) {
//         LOG_ERR("flash_img_init failed: %d", rc);
//         return rc;
//     }

//     /* Initialize a socket and connect */
//     int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
//     if (fd < 0) {
//         LOG_ERR("Failed to create socket: %d", errno);
//         return -errno;
//     }

//     rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
//     if (rc < 0) {
//         LOG_ERR("Connect failed: %d", errno);
//         close(fd);
//         return -errno;
//     }

//     /* Build a minimal HTTP GET request */
//     char request[256];
//     int req_len = snprintk(request, sizeof(request),
//                            "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
//                            path, host);
//     rc = send(fd, request, req_len, 0);
//     if (rc < 0) {
//         LOG_ERR("Send failed: %d", errno);
//         close(fd);
//         return -errno;
//     }

//     /* Read response and feed body to flash writer */
//     uint8_t buf[OTA_BUF_SIZE];
//     bool header_done = false;
//     ssize_t n;
//     int parse_rc = 0;

//     while ((n = recv(fd, buf, sizeof(buf), 0)) > 0) {
//         uint8_t *p = buf;
//         ssize_t left = n;

//         if (!header_done) {
//             /* Find end of headers */
//             uint8_t *endhdr = (uint8_t *)memmem(p, left, "\r\n\r\n", 4);
//             if (endhdr) {
//                 size_t hdrlen = (endhdr + 4) - p;
//                 left -= hdrlen;
//                 p += hdrlen;
//                 header_done = true;
//                 if (left == 0) {
//                     continue;
//                 }
//             } else {
//                 /* header spans more than this chunk; skip until we find end */
//                 continue;
//             }
//         }

//         /* p points at body chunk of length left */
//         parse_rc = http_body_cb(NULL, p, left, NULL);
//         if (parse_rc) {
//             LOG_ERR("Body handler failed: %d", parse_rc);
//             break;
//         }
//     }

//     if (n < 0) {
//         LOG_ERR("recv error: %d", errno);
//         close(fd);
//         return -errno;
//     }

//     close(fd);

//     if (parse_rc != 0) {
//         on_download_complete(parse_rc);
//         return parse_rc;
//     }

//     /* Completed OK */
//     on_download_complete(0);
//     return 0;
// }