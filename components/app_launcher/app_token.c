// SPDX-License-Identifier: Apache-2.0
#include "include/app_token.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WAN 1e4
#define YI 1e8
#define COUNT_MAX 1e18          /* Anything larger is a broken response. */
#define WINDOW_MAX_S (5 * 3600)

/* Next JSON number after @p key within [p, end); advances *p past it. */
static bool number_after(const char **p, const char *end, const char *key, double *out)
{
    const char *at = strstr(*p, key);
    if (!at || at >= end) {
        return false;
    }
    at += strlen(key);
    char *stop = NULL;
    const double value = strtod(at, &stop);
    if (stop == at || !isfinite(value)) {
        return false;
    }
    *out = value;
    *p = stop;
    return true;
}

static bool count_after(const char **p, const char *end, const char *key, uint64_t *out)
{
    double value = 0.0;
    if (!number_after(p, end, key, &value) || value < 0.0 || value > COUNT_MAX) {
        return false;
    }
    *out = (uint64_t)value;
    return true;
}

/* First character of the value of @p key ("\"name\""), past the colon and
 * any spaces; NULL if the key is missing or not followed by @p opener. */
static const char *value_of(const char *json, const char *key, char opener)
{
    const char *at = strstr(json, key);
    if (!at) {
        return NULL;
    }
    at += strlen(key);
    while (*at == ' ') {
        ++at;
    }
    if (*at++ != ':') {
        return NULL;
    }
    while (*at == ' ') {
        ++at;
    }
    return *at == opener ? at : NULL;
}

/* End of the JSON array opened at @p open ('['), or NULL. Nested arrays and
 * objects are skipped; the bridge never puts brackets inside strings here. */
static const char *array_end(const char *open)
{
    int depth = 0;
    for (const char *p = open; *p; ++p) {
        if (*p == '[' || *p == '{') {
            ++depth;
        } else if ((*p == ']' || *p == '}') && --depth == 0) {
            return p;
        }
    }
    return NULL;
}

static bool parse_views(const char *json, app_token_t *out)
{
    const char *open = value_of(json, "\"views\"", '[');
    const char *end = open ? array_end(open) : NULL;
    if (!end) {
        return false;
    }
    const char *p = open;
    for (int i = 0; i < APP_TOKEN_VIEWS; ++i) {
        app_token_view_t *v = &out->views[i];
        /* The bridge writes the keys in this order inside each view. */
        if (!count_after(&p, end, "\"total\":", &v->total) ||
                !count_after(&p, end, "\"claude\":", &v->claude) ||
                !count_after(&p, end, "\"codex\":", &v->codex)) {
            return false;
        }
    }
    return true;
}

static bool parse_days(const char *json, app_token_t *out)
{
    const char *open = value_of(json, "\"days\"", '[');
    const char *end = open ? array_end(open) : NULL;
    if (!end) {
        return false;
    }
    const char *p = open + 1;
    for (int i = 0; i < APP_TOKEN_DAYS; ++i) {
        char *stop = NULL;
        const double value = strtod(p, &stop);
        if (stop == p || stop > end || !isfinite(value) || value < 0.0 || value > COUNT_MAX) {
            return false;
        }
        out->days[i] = (uint64_t)value;
        p = stop;
        while (*p == ',' || *p == ' ') {
            ++p;
        }
    }
    return true;
}

bool app_token_parse(const char *json, app_token_t *out)
{
    if (!json || !out) {
        return false;
    }
    app_token_t parsed = {.valid = true};
    const char *end = json + strlen(json);
    const char *p = json;
    double wday = 0.0;
    if (!parse_views(json, &parsed) || !parse_days(json, &parsed) ||
            !number_after(&p, end, "\"today_wday\":", &wday) || wday < 0.0 || wday > 6.0) {
        return false;
    }
    parsed.today_wday = (uint8_t)wday;
    const char *window = value_of(json, "\"window\"", '{');
    if (window) {
        double left = 0.0;
        double frac = 0.0;
        const char *q = window;
        if (number_after(&q, end, "\"left_s\":", &left) && number_after(&q, end, "\"frac\":", &frac) &&
                left >= 0.0 && left <= WINDOW_MAX_S) {
            parsed.has_window = true;
            parsed.window_left_s = (uint32_t)left;
            parsed.window_frac = frac < 0.0 ? 0.0f : frac > 1.0 ? 1.0f : (float)frac;
        }
    }
    *out = parsed;
    return true;
}

void app_token_format(uint64_t count, char *number, size_t size, const char **unit)
{
    if (!number || !size || !unit) {
        return;
    }
    if (count < WAN) {
        snprintf(number, size, "%llu", (unsigned long long)count);
        *unit = "";
        return;
    }
    /* Tiers switch where the rounded text would grow a digit (99.96 shows "100"). */
    const bool yi = count >= YI || (double)count / WAN >= WAN - 0.5;
    const double value = (double)count / (yi ? YI : WAN);
    *unit = yi ? "亿" : "万";
    if (value >= 99.95) {   /* No thousands separators with 万/亿: "3842 万". */
        snprintf(number, size, "%.0f", value);
    } else if (value >= 9.995 || !yi) {
        snprintf(number, size, "%.1f", value);
    } else {
        snprintf(number, size, "%.2f", value);
    }
}
