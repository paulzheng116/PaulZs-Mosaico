// SPDX-License-Identifier: Apache-2.0
#pragma once
/* AI token usage view model, fed by the Mac bridge (ai-passport
 * tools/passport_bridge.py, GET /v1/token) through the device network service.
 * Pure data, the response parser and number formatting. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    APP_TOKEN_VIEWS = 3,     /* Today, this week, this month. */
    APP_TOKEN_DAYS = 7,      /* Last seven days, today last. */
};

typedef enum {
    APP_BRIDGE_IDLE = 0,     /* The token page is closed (or no network service). */
    APP_BRIDGE_SEARCHING,    /* Listening for the bridge's LAN beacon. */
    APP_BRIDGE_FOUND,
    APP_BRIDGE_FAILED,       /* Found, but the last request failed. */
} app_bridge_state_t;

typedef struct {
    uint64_t total, claude, codex;
} app_token_view_t;

typedef struct {
    bool valid;
    app_token_view_t views[APP_TOKEN_VIEWS];
    uint64_t days[APP_TOKEN_DAYS];
    uint8_t today_wday;      /* 0 = Sunday. */
    bool has_window;         /* A Claude Code 5-hour window is open. */
    uint32_t window_left_s;
    float window_frac;       /* 0..1 of the window used. */
    uint32_t age_s;          /* Seconds since the sample was fetched. */
} app_token_t;

/** Parse a /v1/token body into @p out; false (and @p out untouched) if malformed. */
bool app_token_parse(const char *json, app_token_t *out);

/** Split @p count into a number and a Chinese unit for display: "8765" "",
 * "12.5" "万", "3842" "万", "1.23" "亿" (no thousands separators). */
void app_token_format(uint64_t count, char *number, size_t size, const char **unit);
