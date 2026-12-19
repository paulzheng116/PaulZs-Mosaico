// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Weather and clock view models shared by the renderer, the Host stand-in and
 * the device network service. Pure data plus WMO code text. */
#include <stdbool.h>
#include <stdint.h>

/* Icon families drawn on screen (AI Passport pixel icons). */
typedef enum {
    APP_WX_SUN = 0,
    APP_WX_PARTLY,
    APP_WX_CLOUD,
    APP_WX_RAIN,
    APP_WX_KINDS,
} app_wx_kind_t;

typedef enum {
    APP_NET_OFF = 0,        /* No network service (Host). */
    APP_NET_NO_CONFIG,      /* No Wi-Fi saved in Vibe Mode. */
    APP_NET_CONNECTING,
    APP_NET_ONLINE,
    APP_NET_OFFLINE,        /* Configured but the link is down. */
} app_net_state_t;

typedef struct {
    bool valid;
    uint8_t wmo_code;       /* Open-Meteo weather_code (WMO 4677 subset). */
    int16_t temp_c, high_c, low_c;
    uint32_t age_s;         /* Seconds since the sample was fetched. */
} app_weather_t;

typedef struct {
    bool valid;             /* Wall clock has been synchronized. */
    uint16_t year;
    uint8_t month, day, weekday;   /* weekday 0 = Sunday. */
    uint8_t hour, minute, second;
} app_clock_t;

/** Short Chinese condition text, e.g. "多云". */
const char *app_weather_text(uint8_t wmo_code);
app_wx_kind_t app_weather_kind(uint8_t wmo_code);
/** "日".."六" for weekday 0..6. */
const char *app_weekday_text(uint8_t weekday);
