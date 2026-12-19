// SPDX-License-Identifier: Apache-2.0
#include "include/app_weather.h"

#include <stddef.h>

typedef struct {
    uint8_t first, last;   /* Inclusive WMO code range. */
    const char *text;
    app_wx_kind_t kind;
} wmo_entry_t;

static const wmo_entry_t WMO[] = {
    {0, 0, "晴", APP_WX_SUN},
    {1, 1, "少云", APP_WX_PARTLY},
    {2, 2, "多云", APP_WX_PARTLY},
    {3, 3, "阴", APP_WX_CLOUD},
    {45, 48, "雾", APP_WX_CLOUD},
    {51, 55, "毛毛雨", APP_WX_RAIN},
    {56, 57, "冻雨", APP_WX_RAIN},
    {61, 61, "小雨", APP_WX_RAIN},
    {63, 63, "中雨", APP_WX_RAIN},
    {65, 65, "大雨", APP_WX_RAIN},
    {66, 67, "冻雨", APP_WX_RAIN},
    {71, 71, "小雪", APP_WX_CLOUD},
    {73, 73, "中雪", APP_WX_CLOUD},
    {75, 77, "大雪", APP_WX_CLOUD},
    {80, 82, "阵雨", APP_WX_RAIN},
    {85, 86, "阵雪", APP_WX_CLOUD},
    {95, 99, "雷阵雨", APP_WX_RAIN},
};

static const char *const WEEKDAYS[7] = {"日", "一", "二", "三", "四", "五", "六"};

static const wmo_entry_t *find(uint8_t code)
{
    for (size_t i = 0; i < sizeof(WMO) / sizeof(WMO[0]); ++i) {
        if (code >= WMO[i].first && code <= WMO[i].last) {
            return &WMO[i];
        }
    }
    return NULL;
}

const char *app_weather_text(uint8_t wmo_code)
{
    const wmo_entry_t *entry = find(wmo_code);
    return entry ? entry->text : "未知";
}

app_wx_kind_t app_weather_kind(uint8_t wmo_code)
{
    const wmo_entry_t *entry = find(wmo_code);
    return entry ? entry->kind : APP_WX_CLOUD;
}

const char *app_weekday_text(uint8_t weekday)
{
    return weekday < 7 ? WEEKDAYS[weekday] : "";
}
