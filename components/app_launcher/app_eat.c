// SPDX-License-Identifier: Apache-2.0
#include "include/app_eat.h"

#include <math.h>
#include <stddef.h>

enum {
    SPIN_MS = 3000,
    SPIN_LOOPS = 2,              /* Full turns before the offset to the pick. */
    MAX_DISHES = 10,
    BREAKFAST_UNTIL = 10,        /* Hour boundaries, local time. */
    LUNCH_UNTIL = 15,
    DINNER_UNTIL = 21,
    LATE_FROM_MIDNIGHT_UNTIL = 5,
};

typedef struct {
    const char *name;
    uint8_t count;
    const char *dishes[MAX_DISHES];
} meal_menu_t;

static const meal_menu_t MENUS[APP_EAT_MEALS] = {
    {"早餐", 8, {"肠粉", "豆浆油条", "煎饼果子", "鲜肉包子", "牛肉粉", "三明治", "皮蛋瘦肉粥", "鸡蛋灌饼"}},
    {"午餐", 10, {"猪脚饭", "烧腊饭", "黄焖鸡", "牛肉面", "麻辣烫", "酸菜鱼", "沙县小吃", "轻食沙拉", "寿司", "螺蛳粉"}},
    {"晚餐", 10, {"潮汕牛肉火锅", "湘菜", "烤鱼", "日料", "椰子鸡", "披萨", "煲仔饭", "烧烤", "粤菜", "韩式炸鸡"}},
    {"夜宵", 8, {"烧烤", "小龙虾", "砂锅粥", "干炒牛河", "关东煮", "泡面", "糖水", "生蚝"}},
};

static uint32_t next_random(app_eat_t *eat)
{
    eat->rng ^= eat->rng << 13;
    eat->rng ^= eat->rng >> 17;
    eat->rng ^= eat->rng << 5;
    return eat->rng;
}

/* A random dish different from the one on the payline. */
static int8_t other_dish(app_eat_t *eat, int current)
{
    const uint8_t count = MENUS[eat->meal].count;
    if (current < 0 || count < 2) {
        return (int8_t)(next_random(eat) % count);
    }
    const uint32_t shift = 1U + next_random(eat) % (count - 1U);
    return (int8_t)(((uint32_t)current + shift) % count);
}

/* Quartic ease-out: fast start, a long slow crawl onto the pick. */
static float ease_out(float u)
{
    const float rest = 1.0f - u;
    return 1.0f - rest * rest * rest * rest;
}

app_eat_meal_t app_eat_meal_for_hour(int hour)
{
    if (hour < 0 || hour > 23) {
        return APP_EAT_LUNCH;
    }
    if (hour < LATE_FROM_MIDNIGHT_UNTIL || hour >= DINNER_UNTIL) {
        return APP_EAT_LATE;
    }
    if (hour < BREAKFAST_UNTIL) {
        return APP_EAT_BREAKFAST;
    }
    return hour < LUNCH_UNTIL ? APP_EAT_LUNCH : APP_EAT_DINNER;
}

void app_eat_init(app_eat_t *eat, uint32_t seed, int hour)
{
    if (!eat) {
        return;
    }
    *eat = (app_eat_t) {
        .meal = app_eat_meal_for_hour(hour),
        .dish = -1,
        .target = -1,
        .rng = seed ? seed : 0x9E3779B9U,
    };
}

void app_eat_set_meal(app_eat_t *eat, app_eat_meal_t meal)
{
    if (eat && !eat->spinning && (unsigned)meal < APP_EAT_MEALS && meal != eat->meal) {
        eat->meal = meal;
        eat->dish = -1;
        eat->pos = 0.0f;
        eat->shown = 0;
    }
}

bool app_eat_spin(app_eat_t *eat, int64_t now_ms)
{
    if (!eat || eat->spinning) {
        return false;
    }
    const int count = MENUS[eat->meal].count;
    const int current = (int)lroundf(eat->pos) % count;
    eat->target = other_dish(eat, eat->dish < 0 ? -1 : current);
    eat->from = (float)current;
    eat->pos = eat->from;
    eat->travel = (uint16_t)(SPIN_LOOPS * count + (eat->target - current + count) % count);
    eat->shown = current;
    eat->start_ms = now_ms;
    eat->spinning = true;
    return true;
}

app_eat_event_t app_eat_tick(app_eat_t *eat, int64_t now_ms)
{
    if (!eat || !eat->spinning) {
        return APP_EAT_EV_NONE;
    }
    const float u = (float)(now_ms - eat->start_ms) / SPIN_MS;
    if (u >= 1.0f) {
        eat->spinning = false;
        eat->dish = eat->target;
        eat->pos = (float)eat->target;
        eat->shown = eat->target;
        return APP_EAT_EV_LAND;
    }
    eat->pos = eat->from + eat->travel * ease_out(u > 0.0f ? u : 0.0f);
    const int32_t shown = (int32_t)lroundf(eat->pos);
    if (shown != eat->shown) {
        eat->shown = shown;
        return APP_EAT_EV_STEP;
    }
    return APP_EAT_EV_NONE;
}

float app_eat_reel_pos(const app_eat_t *eat)
{
    return eat ? eat->pos : 0.0f;
}

const char *app_eat_meal_name(app_eat_meal_t meal)
{
    return (unsigned)meal < APP_EAT_MEALS ? MENUS[meal].name : "";
}

uint8_t app_eat_dish_count(app_eat_meal_t meal)
{
    return (unsigned)meal < APP_EAT_MEALS ? MENUS[meal].count : 0;
}

const char *app_eat_dish_name(app_eat_meal_t meal, int dish)
{
    if ((unsigned)meal >= APP_EAT_MEALS || dish < 0 || dish >= MENUS[meal].count) {
        return "";
    }
    return MENUS[meal].dishes[dish];
}
