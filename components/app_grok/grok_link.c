// SPDX-License-Identifier: Apache-2.0
/* LAN link to the Mac bridge (see private/grok_link.h). The link task owns both
 * sockets and is the only reader of the uplink ring. */
#include "private/grok_link.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "grok_link";

enum {
    LINK_TASK_STACK = 6144,
    LINK_TASK_PRIORITY = 5,
    LINK_COMMANDS = 8,
    HEADER_BYTES = 3,
    RX_MAX_PAYLOAD = 8192,          /* The bridge sends at most 100 ms of audio per frame. */
    TX_AUDIO_BYTES = 1280,          /* 40 ms of 16 kHz mono PCM16 per frame. */
    HELLO_BYTES = 96,
    POLL_MS = 10,
    IO_TIMEOUT_MS = 2000,           /* Wi-Fi retries can stall a frame for over half a second. */
    CONNECT_TIMEOUT_MS = 1500,
    READY_TIMEOUT_MS = 3000,
    DISCOVER_EVERY_MS = 2000,
    DISCOVER_WAIT_MS = 400,
    RETRY_MS = 1000,
    REFUSED_RETRY_MS = 10000,
    NO_WIFI_POLL_MS = 500,
    NAP_SLICE_MS = 50,
    PING_EVERY_MS = 5000,
    SILENT_LIMIT_MS = 15000,
    STOP_WAIT_MS = 3000,
    PROTOCOL_VERSION = 1,
};
#define STA_IFKEY "WIFI_STA_DEF"
#define DISCOVER_MAGIC "POTATO-GROK/1 DISCOVER"
#define HERE_MAGIC "POTATO-GROK/1 HERE "

typedef struct {
    uint8_t frame;
    uint8_t turn;
} link_command_t;

typedef enum {
    SERVE_LOST = 0,     /* Reconnect soon. */
    SERVE_REFUSED,      /* The bridge refused this device; back off. */
} serve_end_t;

static TaskHandle_t s_task;
static QueueHandle_t s_commands;
static SemaphoreHandle_t s_done;
static atomic_bool s_run;
static atomic_int s_state = GROK_LINK_NO_WIFI;
static grok_link_handlers_t s_handlers;
static grok_ring_t *s_uplink;
static uint8_t *s_rx;               /* RX_MAX_PAYLOAD, owned by the link task while it runs. */

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void set_state(grok_link_state_t state)
{
    atomic_store(&s_state, (int)state);
}

/* Sleep in short slices so a stop request is seen quickly. */
static void nap(int ms)
{
    while (ms > 0 && atomic_load(&s_run)) {
        vTaskDelay(pdMS_TO_TICKS(NAP_SLICE_MS));
        ms -= NAP_SLICE_MS;
    }
}

static bool station_ip(esp_netif_ip_info_t *ip)
{
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(STA_IFKEY);
    return netif && esp_netif_get_ip_info(netif, ip) == ESP_OK && ip->ip.addr != 0;
}

static void set_timeouts(int fd, int ms)
{
    const struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000};
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

/* ---- Discovery ---------------------------------------------------------- */

static bool parse_here(const char *reply, int len, uint16_t *port)
{
    const size_t magic = strlen(HERE_MAGIC);
    if (len <= (int)magic || strncmp(reply, HERE_MAGIC, magic) != 0) {
        return false;
    }
    const long value = strtol(reply + magic, NULL, 10);
    if (value <= 0 || value > 65535) {
        return false;
    }
    *port = (uint16_t)value;
    return true;
}

/* Broadcast once and wait briefly for a bridge to answer. */
static bool discover(const esp_netif_ip_info_t *ip, const char *mac, struct sockaddr_in *bridge)
{
    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) {
        return false;
    }
    const int yes = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    set_timeouts(fd, DISCOVER_WAIT_MS);
    char probe[64];
    const int probe_len = snprintf(probe, sizeof(probe), "%s %s", DISCOVER_MAGIC, mac);
    const uint32_t targets[] = {ip->ip.addr | ~ip->netmask.addr, htonl(INADDR_BROADCAST)};
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); ++i) {
        const struct sockaddr_in to = {
            .sin_family = AF_INET, .sin_port = htons(GROK_LINK_PORT), .sin_addr.s_addr = targets[i],
        };
        (void)sendto(fd, probe, probe_len, 0, (const struct sockaddr *)&to, sizeof(to));
    }
    bool found = false;
    const int64_t until = now_ms() + DISCOVER_WAIT_MS;
    while (!found && now_ms() < until && atomic_load(&s_run)) {
        char reply[48];
        struct sockaddr_in from = {0};
        socklen_t from_len = sizeof(from);
        const int got = recvfrom(fd, reply, sizeof(reply) - 1, 0, (struct sockaddr *)&from, &from_len);
        if (got <= 0) {
            break;
        }
        reply[got] = '\0';
        uint16_t port = 0;
        if (parse_here(reply, got, &port)) {
            *bridge = from;
            bridge->sin_port = htons(port);
            found = true;
        }
    }
    close(fd);
    return found;
}

/* ---- Framing ------------------------------------------------------------ */

static bool send_all(int fd, const void *data, size_t len)
{
    const uint8_t *at = data;
    while (len) {
        const int sent = send(fd, at, len, 0);
        if (sent <= 0) {
            return false;
        }
        at += sent;
        len -= (size_t)sent;
    }
    return true;
}

static bool recv_all(int fd, void *data, size_t len)
{
    uint8_t *at = data;
    while (len) {
        const int got = recv(fd, at, len, 0);
        if (got <= 0) {
            return false;
        }
        at += got;
        len -= (size_t)got;
    }
    return true;
}

static bool send_frame(int fd, uint8_t type, const void *payload, size_t len)
{
    const uint8_t header[HEADER_BYTES] = {type, (uint8_t)(len & 0xff), (uint8_t)(len >> 8)};
    return send_all(fd, header, sizeof(header)) && (!len || send_all(fd, payload, len));
}

/* Read one whole frame into s_rx. */
static bool recv_frame(int fd, uint8_t *type, size_t *len)
{
    uint8_t header[HEADER_BYTES];
    if (!recv_all(fd, header, sizeof(header))) {
        return false;
    }
    *type = header[0];
    *len = (size_t)header[1] | ((size_t)header[2] << 8);
    if (*len > RX_MAX_PAYLOAD) {
        ESP_LOGW(TAG, "frame 0x%02x too long (%u)", *type, (unsigned)*len);
        return false;
    }
    return !*len || recv_all(fd, s_rx, *len);
}

static bool readable(int fd, int wait_ms)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {.tv_sec = 0, .tv_usec = wait_ms * 1000};
    return select(fd + 1, &set, NULL, NULL, &tv) > 0;
}

/* ---- Session ------------------------------------------------------------ */

static int connect_bridge(const struct sockaddr_in *bridge)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        return -1;
    }
    const int flags = fcntl(fd, F_GETFL, 0);
    (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    bool ok = connect(fd, (const struct sockaddr *)bridge, sizeof(*bridge)) == 0;
    if (!ok && errno == EINPROGRESS) {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        struct timeval tv = {.tv_sec = CONNECT_TIMEOUT_MS / 1000, .tv_usec = (CONNECT_TIMEOUT_MS % 1000) * 1000};
        int error = 0;
        socklen_t error_len = sizeof(error);
        ok = select(fd + 1, NULL, &set, NULL, &tv) > 0 &&
             getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &error_len) == 0 && error == 0;
    }
    (void)fcntl(fd, F_SETFL, flags);
    if (!ok) {
        close(fd);
        return -1;
    }
    const int yes = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
    set_timeouts(fd, IO_TIMEOUT_MS);
    return fd;
}

/* Introduce the device and wait for READY; false when refused or silent. */
static bool handshake(int fd, const char *mac, bool *refused)
{
    char hello[HELLO_BYTES];
    const int len = snprintf(hello, sizeof(hello), "{\"device\":\"potato\",\"mac\":\"%s\",\"proto\":%d}",
                             mac, PROTOCOL_VERSION);
    if (!send_frame(fd, GROK_FRAME_HELLO, hello, (size_t)len)) {
        return false;
    }
    const int64_t until = now_ms() + READY_TIMEOUT_MS;
    while (now_ms() < until && atomic_load(&s_run)) {
        if (!readable(fd, POLL_MS * 10)) {
            continue;
        }
        uint8_t type = 0;
        size_t payload = 0;
        if (!recv_frame(fd, &type, &payload)) {
            return false;
        }
        if (type == GROK_FRAME_READY) {
            return true;
        }
        if (type == GROK_FRAME_ERROR && payload >= 2) {
            *refused = s_rx[1] == GROK_LINK_ERR_NOT_PAIRED;
            s_handlers.on_error(0, s_rx[1]);
            return false;
        }
    }
    return false;
}

static void dispatch(uint8_t type, size_t len)
{
    switch (type) {
    case GROK_FRAME_AUDIO_DOWN:
        if (len > 1) {
            s_handlers.on_audio(s_rx[0], s_rx + 1, (len - 1) & ~(size_t)1);
        }
        break;
    case GROK_FRAME_TURN_END:
        if (len >= 1) {
            s_handlers.on_turn_end(s_rx[0]);
        }
        break;
    case GROK_FRAME_ERROR:
        if (len >= 2) {
            s_handlers.on_error(s_rx[0], s_rx[1]);
        }
        break;
    default:
        break;   /* PONG and unknown frames only prove the link is alive. */
    }
}

/* Send the microphone audio queued so far; @p all also sends a short tail. */
static bool send_uplink(int fd, bool all)
{
    static uint8_t chunk[TX_AUDIO_BYTES];
    for (;;) {
        const size_t used = grok_ring_used(s_uplink) & ~(size_t)1;
        if (!used || (!all && used < TX_AUDIO_BYTES)) {
            return true;
        }
        const size_t len = grok_ring_read(s_uplink, chunk, used < TX_AUDIO_BYTES ? used : TX_AUDIO_BYTES);
        if (!send_frame(fd, GROK_FRAME_AUDIO_UP, chunk, len)) {
            return false;
        }
    }
}

/* Apply one queued command; @p turn_open tracks whether audio may flow. */
static bool run_command(int fd, const link_command_t *cmd, bool *turn_open)
{
    switch (cmd->frame) {
    case GROK_FRAME_TALK:
        /* Audio captured before this point belongs to no turn. */
        grok_ring_drop(s_uplink);
        *turn_open = true;
        break;
    case GROK_FRAME_SEND:
        if (*turn_open && !send_uplink(fd, true)) {
            return false;
        }
        *turn_open = false;
        break;
    case GROK_FRAME_CANCEL:
        grok_ring_drop(s_uplink);
        *turn_open = false;
        break;
    default:
        return true;
    }
    return send_frame(fd, cmd->frame, &cmd->turn, 1);
}

static serve_end_t serve(int fd, const char *mac)
{
    bool refused = false;
    if (!handshake(fd, mac, &refused)) {
        return refused ? SERVE_REFUSED : SERVE_LOST;
    }
    xQueueReset(s_commands);
    set_state(GROK_LINK_UP);
    ESP_LOGI(TAG, "bridge ready");
    int64_t last_rx = now_ms();
    int64_t last_ping = last_rx;
    bool turn_open = false;
    esp_netif_ip_info_t ip;
    while (atomic_load(&s_run) && station_ip(&ip)) {
        if (readable(fd, POLL_MS)) {
            uint8_t type = 0;
            size_t len = 0;
            if (!recv_frame(fd, &type, &len)) {
                break;
            }
            last_rx = now_ms();
            dispatch(type, len);
        }
        link_command_t cmd;
        bool ok = true;
        while (ok && xQueueReceive(s_commands, &cmd, 0) == pdTRUE) {
            ok = run_command(fd, &cmd, &turn_open);
        }
        if (ok && turn_open) {
            ok = send_uplink(fd, false);
        }
        const int64_t now = now_ms();
        if (ok && now - last_ping >= PING_EVERY_MS) {
            last_ping = now;
            ok = send_frame(fd, GROK_FRAME_PING, NULL, 0);
        }
        if (!ok || now - last_rx > SILENT_LIMIT_MS) {
            break;
        }
    }
    ESP_LOGI(TAG, "bridge link closed");
    return SERVE_LOST;
}

static void link_task(void *arg)
{
    (void)arg;
    uint8_t raw[6] = {0};
    char mac[18];
    (void)esp_read_mac(raw, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
    while (atomic_load(&s_run)) {
        esp_netif_ip_info_t ip;
        if (!station_ip(&ip)) {
            set_state(GROK_LINK_NO_WIFI);
            nap(NO_WIFI_POLL_MS);
            continue;
        }
        set_state(GROK_LINK_SEARCHING);
        struct sockaddr_in bridge;
        if (!discover(&ip, mac, &bridge)) {
            nap(DISCOVER_EVERY_MS - DISCOVER_WAIT_MS);
            continue;
        }
        const int fd = connect_bridge(&bridge);
        serve_end_t end = SERVE_LOST;
        if (fd >= 0) {
            end = serve(fd, mac);
            close(fd);
        }
        set_state(GROK_LINK_SEARCHING);
        nap(end == SERVE_REFUSED ? REFUSED_RETRY_MS : RETRY_MS);
    }
    xSemaphoreGive(s_done);
    vTaskDelete(NULL);
}

/* ---- Public ------------------------------------------------------------- */

esp_err_t grok_link_start(const grok_link_handlers_t *handlers, grok_ring_t *uplink)
{
    if (!handlers || !handlers->on_audio || !handlers->on_turn_end || !handlers->on_error || !uplink) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_task) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_done && !(s_done = xSemaphoreCreateBinary())) {
        return ESP_ERR_NO_MEM;
    }
    if (!s_commands && !(s_commands = xQueueCreate(LINK_COMMANDS, sizeof(link_command_t)))) {
        return ESP_ERR_NO_MEM;
    }
    if (!s_rx && !(s_rx = heap_caps_malloc(RX_MAX_PAYLOAD, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))) {
        return ESP_ERR_NO_MEM;
    }
    xQueueReset(s_commands);
    s_handlers = *handlers;
    s_uplink = uplink;
    set_state(GROK_LINK_SEARCHING);
    atomic_store(&s_run, true);
    if (xTaskCreate(link_task, "grok_link", LINK_TASK_STACK, NULL, LINK_TASK_PRIORITY, &s_task) != pdPASS) {
        atomic_store(&s_run, false);
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    /* Modem sleep delays packets by hundreds of ms, which stalls live audio. */
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
    return ESP_OK;
}

bool grok_link_stop(void)
{
    if (!s_task) {
        return true;
    }
    atomic_store(&s_run, false);
    if (xSemaphoreTake(s_done, pdMS_TO_TICKS(STOP_WAIT_MS)) != pdTRUE) {
        ESP_LOGE(TAG, "link task did not stop");
        return false;
    }
    s_task = NULL;
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    set_state(GROK_LINK_NO_WIFI);
    return true;
}

grok_link_state_t grok_link_state(void)
{
    return s_task ? (grok_link_state_t)atomic_load(&s_state) : GROK_LINK_NO_WIFI;
}

bool grok_link_command(uint8_t frame, uint8_t turn)
{
    if (!s_task || grok_link_state() != GROK_LINK_UP) {
        return false;
    }
    const link_command_t cmd = {.frame = frame, .turn = turn};
    return xQueueSend(s_commands, &cmd, 0) == pdTRUE;
}
