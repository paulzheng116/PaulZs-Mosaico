// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Device network service: joins the Wi-Fi saved in Vibe Mode, keeps the wall
 * clock in sync (SNTP, TZ set by the caller), fetches the weather and, while the
 * token page is open, finds the Mac bridge on the LAN and fetches token usage. */
#include <stdbool.h>
#include "app_token.h"
#include "app_weather.h"
#include "esp_err.h"

typedef struct {
    app_net_state_t state;
    app_weather_t weather;     /* age_s is filled in at read time. */
    bool refreshing;
    app_bridge_state_t bridge;
    uint32_t bridge_wait_s;    /* Seconds spent searching, while SEARCHING. */
    app_token_t token;         /* age_s is filled in at read time. */
} app_net_snapshot_t;

/** Start the service task; missing Wi-Fi settings are reported, not an error. */
esp_err_t app_net_start(void);
/** Copy the latest state; safe from any task. */
void app_net_read(app_net_snapshot_t *out);
/** Ask for a weather fetch now (or a reconnect while offline). */
void app_net_request_refresh(void);
/** Listen for the Mac bridge and keep token usage fresh while @p active. */
void app_net_set_token_active(bool active);
/** Ask for a token fetch now. */
void app_net_request_token_refresh(void);
/** Stop the task and release Wi-Fi; waits briefly for it to finish. */
void app_net_stop(void);
