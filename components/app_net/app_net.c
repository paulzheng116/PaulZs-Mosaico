// SPDX-License-Identifier: Apache-2.0
/* One task owns Wi-Fi, SNTP and HTTP. Other tasks only read a copy of the
 * published state under s_lock or set event bits; see include/app_net.h. */
#include "app_net.h"

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/platform_util.h"
#include "mosaico_shared.h"

static const char *TAG = "app_net";

enum {
    TASK_STACK_BYTES = 6144,
    TASK_PRIORITY = 3,
    LOOP_MS = 1000,
    RECONNECT_EVERY_MS = 8000,
    WEATHER_EVERY_S = 30 * 60,
    WEATHER_RETRY_S = 60,
    /* DNS often fails right after the first IP; retry sooner until weather loads once. */
    WEATHER_FIRST_RETRY_S = 10,
    HTTP_TIMEOUT_MS = 10000,
    HTTP_BUFFER_BYTES = 1024,
    BODY_MAX_BYTES = 2048,
    SSID_CAPACITY = 33,
    PASSWORD_CAPACITY = 65,
    STOP_WAIT_MS = 3000,
    STOP_POLL_MS = 50,
    WMO_MAX = 99,
    /* Mac bridge (ai-passport tools/passport_bridge.py): a UDP beacon every 3 s
     * names its HTTP port; usage comes from GET /v1/token. */
    BEACON_PORT = 47821,
    BEACON_BUFFER_BYTES = 96,    /* The beacon is about 50 bytes of JSON. */
    BEACON_READS_PER_LOOP = 4,
    BRIDGE_STALE_MS = 15000,
    TOKEN_EVERY_S = 60,
    TOKEN_RETRY_S = 15,
    URL_CAPACITY = 64,
    PORT_MAX = 65535,
};
#define TEMP_MIN_C (-60.0f)
#define TEMP_MAX_C 60.0f
#define US_PER_S 1000000LL
#define US_PER_MS 1000LL

/* Shenzhen Nanshan, as chosen for AI Passport. */
#define WEATHER_URL "https://api.open-meteo.com/v1/forecast?latitude=22.53&longitude=113.93" \
    "&current=temperature_2m,weather_code&daily=temperature_2m_max,temperature_2m_min" \
    "&timezone=Asia%2FShanghai&forecast_days=1"
#define SNTP_SERVER "ntp.aliyun.com"
#define BRIDGE_SERVICE "\"passport-bridge\""
#define BRIDGE_PORT_KEY "\"port\":"
#define TOKEN_PATH "/v1/token"

#define BIT_GOT_IP BIT0
#define BIT_REFRESH BIT1
#define BIT_STOP BIT2
#define BIT_TOKEN_REFRESH BIT3

/* Net-task-only state of the bridge connection. */
typedef struct {
    int sock;                  /* Beacon listener, -1 while closed. */
    uint32_t ip;               /* Network byte order. */
    uint16_t port;
    int64_t seen_us;           /* Last beacon, 0 none since opening. */
    int64_t next_fetch_us;
} bridge_t;

static SemaphoreHandle_t s_lock;
static EventGroupHandle_t s_events;
static volatile TaskHandle_t s_task;
static app_net_state_t s_state = APP_NET_OFF;
static app_weather_t s_weather;
static int64_t s_weather_at_us;
static bool s_refreshing;
static bool s_token_active;
static app_bridge_state_t s_bridge = APP_BRIDGE_IDLE;
static int64_t s_search_since_us;
static app_token_t s_token;
static int64_t s_token_at_us;

static void publish_state(app_net_state_t state)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_state = state;
    xSemaphoreGive(s_lock);
}

static void publish_refreshing(bool refreshing)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_refreshing = refreshing;
    xSemaphoreGive(s_lock);
}

static bool password_valid(const char *password)
{
    const size_t length = strlen(password);
    if (length == 0) {
        return true;   /* A saved empty password means an open network. */
    }
    if (length < 8 || length > 64) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = (unsigned char)password[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if ((length == 64 && !hex) || c < 0x20 || c > 0x7e) {
            return false;
        }
    }
    return true;
}

static esp_err_t load_credentials(wifi_config_t *config)
{
    char ssid[SSID_CAPACITY] = {0};
    char password[PASSWORD_CAPACITY] = {0};
    esp_err_t err = mosaico_shared_get("wifi_ssid", ssid, sizeof(ssid));
    if (err == ESP_OK) {
        err = mosaico_shared_get("wifi_password", password, sizeof(password));
    }
    if (err == ESP_OK && (!ssid[0] || !password_valid(password))) {
        err = ESP_ERR_INVALID_ARG;
    }
    if (err == ESP_OK) {
        memcpy(config->sta.ssid, ssid, strlen(ssid));
        memcpy(config->sta.password, password, strlen(password));
        config->sta.threshold.authmode = password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    }
    mbedtls_platform_zeroize(ssid, sizeof(ssid));
    mbedtls_platform_zeroize(password, sizeof(password));
    return err;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        (void)esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_events, BIT_GOT_IP);
        publish_state(APP_NET_OFFLINE);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(s_events, BIT_GOT_IP);
        publish_state(APP_NET_ONLINE);
    }
}

static bool number_after(const char *start, const char *key, float *out)
{
    const char *p = strstr(start, key);
    if (!p) {
        return false;
    }
    p += strlen(key);
    char *end = NULL;
    const float value = strtof(p, &end);
    if (end == p || !isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

static bool temp_ok(float value)
{
    return value >= TEMP_MIN_C && value <= TEMP_MAX_C;
}

/* The response shape is fixed by WEATHER_URL; read only the four numbers. */
static bool parse_weather(const char *body, app_weather_t *out)
{
    const char *current = strstr(body, "\"current\":{");
    const char *daily = strstr(body, "\"daily\":{");
    float temp = 0.0f, code = 0.0f, high = 0.0f, low = 0.0f;
    if (!current || !daily ||
            !number_after(current, "\"temperature_2m\":", &temp) ||
            !number_after(current, "\"weather_code\":", &code) ||
            !number_after(daily, "\"temperature_2m_max\":[", &high) ||
            !number_after(daily, "\"temperature_2m_min\":[", &low)) {
        return false;
    }
    if (code < 0.0f || code > WMO_MAX || !temp_ok(temp) || !temp_ok(high) || !temp_ok(low)) {
        return false;
    }
    *out = (app_weather_t) {
        .valid = true,
        .wmo_code = (uint8_t)code,
        .temp_c = (int16_t)lroundf(temp),
        .high_c = (int16_t)lroundf(high),
        .low_c = (int16_t)lroundf(low),
    };
    return true;
}

/* GET @p url into a NUL-terminated heap buffer (caller frees); NULL unless
 * HTTP 200. HTTPS uses the certificate bundle. */
static char *http_get(const char *url, const char *what)
{
    char *body = malloc(BODY_MAX_BYTES);
    if (!body) {
        return NULL;
    }
    const esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = HTTP_BUFFER_BYTES,
        .disable_auto_redirect = true,
        .crt_bundle_attach = strncmp(url, "https:", 6) == 0 ? esp_crt_bundle_attach : NULL,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        free(body);
        return NULL;
    }
    int status = 0;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0) {
        status = esp_http_client_get_status_code(client);
        int total = 0;
        int got = 0;
        while (total < BODY_MAX_BYTES - 1 &&
                (got = esp_http_client_read(client, body + total, BODY_MAX_BYTES - 1 - total)) > 0) {
            total += got;
        }
        body[total] = '\0';
        if (status != 200) {
            ESP_LOGW(TAG, "%s request failed (HTTP %d)", what, status);
        }
    } else {
        ESP_LOGW(TAG, "%s request could not connect", what);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (status != 200) {
        free(body);
        return NULL;
    }
    return body;
}

static bool fetch_weather(void)
{
    char *body = http_get(WEATHER_URL, "weather");
    app_weather_t weather;
    const bool ok = body && parse_weather(body, &weather);
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_weather = weather;
        s_weather_at_us = esp_timer_get_time();
        xSemaphoreGive(s_lock);
    } else if (body) {
        ESP_LOGW(TAG, "weather response not understood");
    }
    free(body);
    return ok;
}

/* ---- Mac bridge ------------------------------------------------------- */

static void publish_bridge(app_bridge_state_t state)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (state == APP_BRIDGE_SEARCHING && s_bridge != APP_BRIDGE_SEARCHING) {
        s_search_since_us = esp_timer_get_time();
    }
    s_bridge = state;
    xSemaphoreGive(s_lock);
}

static bool token_active(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool active = s_token_active;
    xSemaphoreGive(s_lock);
    return active;
}

static void bridge_close(bridge_t *bridge)
{
    if (bridge->sock >= 0) {
        close(bridge->sock);
    }
    *bridge = (bridge_t) {.sock = -1};
}

static void bridge_open(bridge_t *bridge)
{
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        return;
    }
    const int on = 1;
    (void)setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    const struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(BEACON_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (const struct sockaddr *)&addr, sizeof(addr)) != 0 ||
            fcntl(sock, F_SETFL, O_NONBLOCK) != 0) {
        ESP_LOGW(TAG, "bridge beacon port %d unavailable", BEACON_PORT);
        close(sock);
        return;
    }
    *bridge = (bridge_t) {.sock = sock};
}

static void bridge_poll(bridge_t *bridge)
{
    char buffer[BEACON_BUFFER_BYTES];
    for (int i = 0; i < BEACON_READS_PER_LOOP; ++i) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        const int got = recvfrom(bridge->sock, buffer, sizeof(buffer) - 1, 0,
                                 (struct sockaddr *)&from, &from_len);
        if (got <= 0) {
            return;
        }
        buffer[got] = '\0';
        const char *port = strstr(buffer, BRIDGE_PORT_KEY);
        const long value = port ? strtol(port + strlen(BRIDGE_PORT_KEY), NULL, 10) : 0;
        if (!strstr(buffer, BRIDGE_SERVICE) || value <= 0 || value > PORT_MAX) {
            continue;
        }
        if (bridge->ip != from.sin_addr.s_addr || bridge->port != value) {
            ESP_LOGI(TAG, "Mac bridge at %s:%ld", inet_ntoa(from.sin_addr), value);
            bridge->next_fetch_us = 0;   /* New address: fetch right away. */
        }
        bridge->ip = from.sin_addr.s_addr;
        bridge->port = (uint16_t)value;
        bridge->seen_us = esp_timer_get_time();
    }
}

static bool fetch_token(const bridge_t *bridge)
{
    const struct in_addr ip = {.s_addr = bridge->ip};
    char url[URL_CAPACITY];
    snprintf(url, sizeof(url), "http://%s:%u%s", inet_ntoa(ip), (unsigned)bridge->port, TOKEN_PATH);
    char *body = http_get(url, "token");
    app_token_t token;
    const bool ok = body && app_token_parse(body, &token);
    if (ok) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_token = token;
        s_token_at_us = esp_timer_get_time();
        xSemaphoreGive(s_lock);
    } else if (body) {
        ESP_LOGW(TAG, "token response not understood");
    }
    free(body);
    return ok;
}

/* Listen and fetch only while the token page is open. */
static void bridge_step(bridge_t *bridge, bool refresh)
{
    if (!token_active()) {
        if (bridge->sock >= 0) {
            bridge_close(bridge);
            publish_bridge(APP_BRIDGE_IDLE);
        }
        return;
    }
    if (bridge->sock < 0) {
        bridge_open(bridge);
        publish_bridge(APP_BRIDGE_SEARCHING);
        if (bridge->sock < 0) {
            return;
        }
    }
    bridge_poll(bridge);
    const int64_t now = esp_timer_get_time();
    if (!bridge->seen_us || now - bridge->seen_us > BRIDGE_STALE_MS * US_PER_MS) {
        publish_bridge(APP_BRIDGE_SEARCHING);
        return;
    }
    if (refresh || now >= bridge->next_fetch_us) {
        const bool ok = fetch_token(bridge);
        publish_bridge(ok ? APP_BRIDGE_FOUND : APP_BRIDGE_FAILED);
        bridge->next_fetch_us = esp_timer_get_time() + (ok ? TOKEN_EVERY_S : TOKEN_RETRY_S) * US_PER_S;
    }
}

static esp_err_t wifi_up(esp_netif_t **netif)
{
    wifi_config_t config = {0};
    esp_err_t err = load_credentials(&config);
    if (err != ESP_OK) {
        publish_state(APP_NET_NO_CONFIG);
        ESP_LOGI(TAG, "no usable Wi-Fi saved in Vibe Mode");
        return err;
    }
    err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
        err = esp_event_loop_create_default();
        err = err == ESP_ERR_INVALID_STATE ? ESP_OK : err;
    }
    if (err == ESP_OK) {
        *netif = esp_netif_create_default_wifi_sta();
        err = *netif ? ESP_OK : ESP_ERR_NO_MEM;
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;   /* Credentials come from Vibe Mode; keep NVS untouched. */
    if (err == ESP_OK) {
        err = esp_wifi_init(&init);
    }
    if (err == ESP_OK) {
        (void)esp_wifi_set_storage(WIFI_STORAGE_RAM);
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &config);
    }
    mbedtls_platform_zeroize(&config, sizeof(config));
    if (err == ESP_OK) {
        publish_state(APP_NET_CONNECTING);
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
        publish_state(APP_NET_OFFLINE);
    }
    return err;
}

static void wifi_down(esp_netif_t *netif)
{
    (void)esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event);
    (void)esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event);
    (void)esp_wifi_stop();
    (void)esp_wifi_deinit();
    if (netif) {
        esp_netif_destroy_default_wifi(netif);
    }
}

static void net_task(void *arg)
{
    (void)arg;
    esp_netif_t *netif = NULL;
    const esp_err_t up = wifi_up(&netif);
    bool sntp_on = false;
    bool weather_loaded = false;
    int64_t next_weather_us = 0;
    int64_t last_connect_us = esp_timer_get_time();
    bridge_t bridge = {.sock = -1};
    while (up == ESP_OK) {
        const EventBits_t bits = xEventGroupWaitBits(s_events, BIT_REFRESH | BIT_TOKEN_REFRESH | BIT_STOP,
                                                     pdFALSE, pdFALSE, pdMS_TO_TICKS(LOOP_MS));
        if (bits & BIT_STOP) {
            break;
        }
        const bool refresh = bits & BIT_REFRESH;
        const bool token_refresh = bits & BIT_TOKEN_REFRESH;
        xEventGroupClearBits(s_events, BIT_REFRESH | BIT_TOKEN_REFRESH);
        const int64_t now = esp_timer_get_time();
        if (!(xEventGroupGetBits(s_events) & BIT_GOT_IP)) {
            if (refresh || now - last_connect_us >= RECONNECT_EVERY_MS * US_PER_MS) {
                last_connect_us = now;
                (void)esp_wifi_connect();
            }
            continue;
        }
        if (!sntp_on) {
            const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(SNTP_SERVER);
            sntp_on = esp_netif_sntp_init(&sntp) == ESP_OK;
        }
        if (refresh || now >= next_weather_us) {
            publish_refreshing(true);
            const bool ok = fetch_weather();
            publish_refreshing(false);
            weather_loaded = weather_loaded || ok;
            const int64_t wait_s = ok               ? WEATHER_EVERY_S
                                   : weather_loaded ? WEATHER_RETRY_S
                                                    : WEATHER_FIRST_RETRY_S;
            next_weather_us = esp_timer_get_time() + wait_s * US_PER_S;
        }
        bridge_step(&bridge, token_refresh);
    }
    bridge_close(&bridge);
    if (sntp_on) {
        esp_netif_sntp_deinit();
    }
    if (up == ESP_OK) {
        wifi_down(netif);
        publish_state(APP_NET_OFF);
    }
    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t app_net_start(void)
{
    if (s_task) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
    if (!s_events) {
        s_events = xEventGroupCreate();
    }
    if (!s_lock || !s_events) {
        return ESP_ERR_NO_MEM;
    }
    xEventGroupClearBits(s_events, BIT_GOT_IP | BIT_REFRESH | BIT_TOKEN_REFRESH | BIT_STOP);
    TaskHandle_t task = NULL;
    if (xTaskCreate(net_task, "app_net", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_task = task;
    return ESP_OK;
}

void app_net_read(app_net_snapshot_t *out)
{
    if (!out) {
        return;
    }
    *out = (app_net_snapshot_t) {.state = APP_NET_OFF};
    if (!s_lock) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    out->state = s_state;
    out->weather = s_weather;
    out->refreshing = s_refreshing;
    out->bridge = s_bridge;
    out->token = s_token;
    const int64_t at = s_weather_at_us;
    const int64_t token_at = s_token_at_us;
    const int64_t search_since = s_search_since_us;
    xSemaphoreGive(s_lock);
    const int64_t now = esp_timer_get_time();
    if (out->weather.valid) {
        out->weather.age_s = (uint32_t)((now - at) / US_PER_S);
    }
    if (out->token.valid) {
        out->token.age_s = (uint32_t)((now - token_at) / US_PER_S);
    }
    if (out->bridge == APP_BRIDGE_SEARCHING) {
        out->bridge_wait_s = (uint32_t)((now - search_since) / US_PER_S);
    }
}

void app_net_request_refresh(void)
{
    if (s_events && s_task) {
        xEventGroupSetBits(s_events, BIT_REFRESH);
    }
}

void app_net_set_token_active(bool active)
{
    if (!s_lock || !s_events) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool changed = s_token_active != active;
    s_token_active = active;
    xSemaphoreGive(s_lock);
    if (changed && s_task) {
        xEventGroupSetBits(s_events, BIT_TOKEN_REFRESH);   /* Open or close the listener now. */
    }
}

void app_net_request_token_refresh(void)
{
    if (s_events && s_task) {
        xEventGroupSetBits(s_events, BIT_TOKEN_REFRESH);
    }
}

void app_net_stop(void)
{
    if (!s_events || !s_task) {
        return;
    }
    xEventGroupSetBits(s_events, BIT_STOP);
    for (int waited = 0; s_task && waited < STOP_WAIT_MS; waited += STOP_POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(STOP_POLL_MS));
    }
}
