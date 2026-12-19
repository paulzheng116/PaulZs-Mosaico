// SPDX-License-Identifier: Apache-2.0
/* Drink-water page and banner, and the token usage page. */
#include "private/app_ui_view_apps.h"

#include <math.h>
#include <stdio.h>
#include "private/app_ui_layout.h"
#include "private/game_config.h"

enum {
    MS_PER_MIN = 60 * 1000,
    S_PER_MIN = 60,
    S_PER_HOUR = 3600,
    /* Glass: GLASS_COLS x GLASS_ROWS cells of GLASS_PX, narrowing towards the foot. */
    GLASS_PX = 8, GLASS_COLS = 20, GLASS_ROWS = 28, GLASS_TAPER = 3, GLASS_WALL = 1,
    WATER_COUNT_Y = 336, WATER_STATUS_Y = 388, WATER_HINT_Y = 420,
    BANNER_SLIDE_MS = 260, BANNER_ICON_PX = 64,
    /* Token page. */
    TOKEN_NUMBER_Y = 92, TOKEN_SPLIT_Y = 186, TOKEN_SPLIT_H = 14, TOKEN_SPLIT_LABEL_Y = 210,
    TOKEN_BAR_LEFT = 54, TOKEN_BAR_W = 36, TOKEN_BAR_GAP = 20, TOKEN_BAR_CELL = 6,
    TOKEN_BAR_BOTTOM = 346, TOKEN_BAR_MAX_H = 84, TOKEN_DAY_Y = 356,
    TOKEN_WINDOW_Y = 398, TOKEN_WINDOW_BAR_W = 140, TOKEN_STATUS_Y = 430,
    TOKEN_HELP_WAIT_S = 8,
    PERCENT = 100,
};

static const Color FG = UI_COLOR_FG;
static const Color MUT = UI_COLOR_MUT;
static const Color DIM = UI_COLOR_DIM;
static const Color SURFACE1 = UI_COLOR_SURFACE1;
static const Color SURFACE2 = UI_COLOR_SURFACE2;
static const Color SURFACE3 = UI_COLOR_SURFACE3;
static const Color ACCENT_WATER = UI_ACCENT_WATER;
static const Color ACCENT_TOKEN = UI_ACCENT_TOKEN;
static const Color ACCENT_CODEX = UI_ACCENT_CLOCK;

static const char *const WATER_CHIPS[APP_WATER_INTERVALS] = {"30 分", "45 分", "60 分", "90 分"};
static const char *const TOKEN_TABS[APP_TOKEN_VIEWS] = {"今天", "本周", "本月"};
static const char *const WEEKDAYS[7] = {"日", "一", "二", "三", "四", "五", "六"};

static void text(const app_ui_view_t *view, ui_font_t font, const char *utf8, float x, float top,
                 Color color, ui_align_t align)
{
    ui_text_draw(&view->text, font, utf8, x, top, color, align);
}

static Color mix(Color color, float share)
{
    return (Color) {(uint8_t)(color.r * share), (uint8_t)(color.g * share), (uint8_t)(color.b * share), 255};
}

/* ---- Water ------------------------------------------------------------ */

/* Inner columns of glass row @p row: the glass narrows by GLASS_TAPER cells
 * per side from rim to foot. */
static void glass_row(int row, int *c0, int *c1)
{
    const int inset = row * GLASS_TAPER / (GLASS_ROWS - 1);
    *c0 = inset;
    *c1 = GLASS_COLS - 1 - inset;
}

static void draw_glass(int left, int top, float level, int64_t now_ms)
{
    const int fill_rows = (int)lroundf(level * (GLASS_ROWS - 2 * GLASS_WALL));
    const int surface = GLASS_ROWS - GLASS_WALL - fill_rows;
    for (int row = 0; row < GLASS_ROWS; ++row) {
        int c0 = 0, c1 = 0;
        glass_row(row, &c0, &c1);
        const int y = top + row * GLASS_PX;
        if (row == GLASS_ROWS - 1) {
            DrawRectangle(left + c0 * GLASS_PX, y, (c1 - c0 + 1) * GLASS_PX, GLASS_PX, MUT);   /* Foot. */
            continue;
        }
        DrawRectangle(left + c0 * GLASS_PX, y, GLASS_PX, GLASS_PX, MUT);
        DrawRectangle(left + c1 * GLASS_PX, y, GLASS_PX, GLASS_PX, MUT);
        const int in0 = c0 + GLASS_WALL;
        const int in1 = c1 - GLASS_WALL;
        if (fill_rows <= 0 || row < surface) {
            DrawRectangle(left + in0 * GLASS_PX, y, (in1 - in0 + 1) * GLASS_PX, GLASS_PX, SURFACE1);
            continue;
        }
        if (row > surface) {
            DrawRectangle(left + in0 * GLASS_PX, y, (in1 - in0 + 1) * GLASS_PX, GLASS_PX,
                          row % 2 ? ACCENT_WATER : mix(ACCENT_WATER, 0.9f));
            continue;
        }
        /* Surface row: a slow two-cell wave. */
        const int phase = (int)(now_ms / 400) % 4;
        for (int col = in0; col <= in1; ++col) {
            const bool crest = (col + phase) % 4 < 2;
            DrawRectangle(left + col * GLASS_PX, y, GLASS_PX, GLASS_PX, crest ? mix(ACCENT_WATER, 1.0f) : SURFACE1);
        }
    }
}

static void water_status(const app_water_t *water, const app_clock_t *clock, int64_t now_ms, char *out,
                         size_t size)
{
    if (water->cups >= APP_WATER_GOAL) {
        snprintf(out, size, "%s", "今天喝够啦");
    } else if (clock->valid && (clock->hour < APP_WATER_DAY_START_HOUR || clock->hour >= APP_WATER_DAY_END_HOUR)) {
        snprintf(out, size, "%s", "夜里不提醒");
    } else if (water->banner) {
        snprintf(out, size, "%s", "该喝水啦");
    } else {
        const int64_t left = water->next_remind_ms - now_ms;
        const long minutes = left <= 0 ? 0 : (long)((left + MS_PER_MIN - 1) / MS_PER_MIN);
        snprintf(out, size, "%ld 分钟后提醒", minutes);
    }
}

void ui_draw_water(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_water_t *water = &frame->tools->water;
    for (int i = 0; i < APP_WATER_INTERVALS; ++i) {
        ui_draw_chip(view, ui_chip_left(APP_WATER_INTERVALS, UI_WATER_CHIP_W, i), UI_CHIP_Y, UI_WATER_CHIP_W,
                     WATER_CHIPS[i], water->interval == i, ACCENT_WATER);
    }
    const float level = water->cups >= APP_WATER_GOAL ? 1.0f : (float)water->cups / APP_WATER_GOAL;
    draw_glass(UI_WATER_GLASS_X, UI_WATER_GLASS_Y, level, frame->now_ms);
    char line[64];
    snprintf(line, sizeof(line), "%u / %u 杯", (unsigned)water->cups, (unsigned)APP_WATER_GOAL);
    text(view, UI_FONT_M, line, GAME_WIDTH / 2.0f, WATER_COUNT_Y,
         water->cups >= APP_WATER_GOAL ? ACCENT_WATER : FG, UI_ALIGN_CENTER);
    if (app_water_can_undo(water, frame->now_ms)) {
        const Rectangle pill = {UI_WATER_UNDO_X, UI_WATER_UNDO_Y, UI_WATER_UNDO_W, UI_WATER_UNDO_H};
        DrawRectangleRounded(pill, 0.5f, 8, SURFACE2);
        text(view, UI_FONT_S, "撤销", pill.x + pill.width / 2.0f, pill.y + 8.0f, MUT, UI_ALIGN_CENTER);
    }
    water_status(water, &frame->clock, frame->now_ms, line, sizeof(line));
    text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, WATER_STATUS_Y, MUT, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, "点杯子记一杯", GAME_WIDTH / 2.0f, WATER_HINT_Y, DIM, UI_ALIGN_CENTER);
}

void ui_draw_water_banner(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_water_t *water = &frame->tools->water;
    if (!water->banner) {
        return;
    }
    const float t = fminf(1.0f, (float)(frame->now_ms - water->banner_ms) / BANNER_SLIDE_MS);
    const float ease = 1.0f - (1.0f - t) * (1.0f - t);
    const float top = UI_BANNER_Y - (1.0f - ease) * (UI_BANNER_Y + UI_BANNER_H);
    const Rectangle card = {UI_BANNER_X, top, UI_BANNER_W, UI_BANNER_H};
    const Rectangle inner = {card.x + 3.0f, card.y + 3.0f, card.width - 6.0f, card.height - 6.0f};
    DrawRectangleRounded(card, 0.3f, 10, ACCENT_WATER);   /* 3 px accent border. */
    DrawRectangleRounded(inner, 0.3f, 10, SURFACE2);
    const Rectangle src = view->potato_icon.source;
    const Rectangle dest = {card.x + 16.0f, top + (UI_BANNER_H - BANNER_ICON_PX) / 2.0f, BANNER_ICON_PX,
                            BANNER_ICON_PX};
    DrawTexturePro(view->icons.texture, src, dest, (Vector2) {0.0f, 0.0f}, 0.0f, WHITE);
    const float text_x = dest.x + BANNER_ICON_PX + 16.0f;
    text(view, UI_FONT_M, "该喝水啦", text_x, top + 8.0f, FG, UI_ALIGN_LEFT);
    text(view, UI_FONT_S, "点这里记一杯", text_x, top + 54.0f, ACCENT_WATER, UI_ALIGN_LEFT);
}

/* ---- Token usage ------------------------------------------------------ */

static void token_hint(const app_ui_frame_t *frame, char *out, size_t size)
{
    switch (frame->bridge) {
    case APP_BRIDGE_SEARCHING:
        snprintf(out, size, "%s", frame->bridge_wait_s < TOKEN_HELP_WAIT_S ? "正在找 Mac 小服务…"
                                                                            : "请在 Mac 上开小服务");
        break;
    case APP_BRIDGE_FAILED:
        snprintf(out, size, "%s", "没连上 Mac 小服务 · 点一下重试");
        break;
    case APP_BRIDGE_FOUND:
        if (frame->token.age_s < S_PER_MIN) {
            snprintf(out, size, "%s", "刚刚更新 · 点一下刷新");
        } else {
            snprintf(out, size, "%lu 分钟前更新 · 点一下刷新", (unsigned long)(frame->token.age_s / S_PER_MIN));
        }
        break;
    default:
        snprintf(out, size, "%s", frame->net == APP_NET_ONLINE ? "正在找 Mac 小服务…" : "还没联网");
        break;
    }
}

static void draw_big_number(const app_ui_view_t *view, uint64_t count)
{
    char number[24];
    const char *unit = "";
    app_token_format(count, number, sizeof(number), &unit);
    const int number_w = ui_text_width(&view->text, UI_FONT_L, number);
    const int unit_w = *unit ? ui_text_width(&view->text, UI_FONT_M, unit) + 8 : 0;
    const float left = (GAME_WIDTH - (float)(number_w + unit_w)) / 2.0f;
    text(view, UI_FONT_L, number, left, TOKEN_NUMBER_Y, FG, UI_ALIGN_LEFT);
    if (*unit) {
        const float unit_top = TOKEN_NUMBER_Y + ui_text_line_px(UI_FONT_L) - ui_text_line_px(UI_FONT_M) - 4.0f;
        text(view, UI_FONT_M, unit, left + number_w + 8.0f, unit_top, ACCENT_TOKEN, UI_ALIGN_LEFT);
    }
}

static void draw_split(const app_ui_view_t *view, const app_token_view_t *usage)
{
    const float left = 40.0f;
    const float width = GAME_WIDTH - 80.0f;
    const uint64_t sum = usage->claude + usage->codex;
    const float share = sum ? (float)usage->claude / (float)sum : 0.0f;
    DrawRectangleRounded((Rectangle) {left, TOKEN_SPLIT_Y, width, TOKEN_SPLIT_H}, 1.0f, 6, SURFACE2);
    if (sum) {
        DrawRectangleRounded((Rectangle) {left, TOKEN_SPLIT_Y, width, TOKEN_SPLIT_H}, 1.0f, 6, ACCENT_CODEX);
        if (share > 0.0f) {
            DrawRectangleRounded((Rectangle) {left, TOKEN_SPLIT_Y, width * share, TOKEN_SPLIT_H}, 1.0f, 6,
                                 ACCENT_TOKEN);
        }
    }
    char line[24];
    const int claude_pct = (int)lroundf(share * PERCENT);
    snprintf(line, sizeof(line), "Claude %d%%", sum ? claude_pct : 0);
    text(view, UI_FONT_S, line, left, TOKEN_SPLIT_LABEL_Y, ACCENT_TOKEN, UI_ALIGN_LEFT);
    snprintf(line, sizeof(line), "Codex %d%%", sum ? PERCENT - claude_pct : 0);
    text(view, UI_FONT_S, line, left + width, TOKEN_SPLIT_LABEL_Y, ACCENT_CODEX, UI_ALIGN_RIGHT);
}

static void draw_days(const app_ui_view_t *view, const app_token_t *token)
{
    uint64_t most = 1;
    for (int i = 0; i < APP_TOKEN_DAYS; ++i) {
        most = token->days[i] > most ? token->days[i] : most;
    }
    for (int i = 0; i < APP_TOKEN_DAYS; ++i) {
        const bool today = i == APP_TOKEN_DAYS - 1;
        const float x = TOKEN_BAR_LEFT + (float)i * (TOKEN_BAR_W + TOKEN_BAR_GAP);
        int cells = (int)lroundf((float)token->days[i] / (float)most * (TOKEN_BAR_MAX_H / TOKEN_BAR_CELL));
        cells = token->days[i] && cells < 1 ? 1 : cells;
        DrawRectangle((int)x, TOKEN_BAR_BOTTOM - TOKEN_BAR_CELL, TOKEN_BAR_W, TOKEN_BAR_CELL, SURFACE2);
        if (cells) {
            DrawRectangle((int)x, TOKEN_BAR_BOTTOM - cells * TOKEN_BAR_CELL, TOKEN_BAR_W, cells * TOKEN_BAR_CELL,
                          today ? ACCENT_TOKEN : SURFACE3);
        }
        const int wday = ((int)token->today_wday - (APP_TOKEN_DAYS - 1 - i) + 2 * APP_TOKEN_DAYS) % 7;
        text(view, UI_FONT_S, WEEKDAYS[wday], x + TOKEN_BAR_W / 2.0f, TOKEN_DAY_Y, today ? ACCENT_TOKEN : DIM,
             UI_ALIGN_CENTER);
    }
}

static void draw_window(const app_ui_view_t *view, const app_token_t *token)
{
    char line[64];
    if (token->has_window) {
        const long left = token->window_left_s > 0 ? (long)token->window_left_s : 0;
        snprintf(line, sizeof(line), "5 小时窗口 剩 %ld:%02ld", left / S_PER_HOUR, left % S_PER_HOUR / S_PER_MIN);
    } else {
        snprintf(line, sizeof(line), "%s", "5 小时窗口 未开始");
    }
    const int width = ui_text_width(&view->text, UI_FONT_S, line);
    const float left_x = (GAME_WIDTH - (float)(width + 16 + TOKEN_WINDOW_BAR_W)) / 2.0f;
    text(view, UI_FONT_S, line, left_x, TOKEN_WINDOW_Y, MUT, UI_ALIGN_LEFT);
    const Rectangle bar = {left_x + width + 16.0f, TOKEN_WINDOW_Y + 9.0f, TOKEN_WINDOW_BAR_W, 10.0f};
    DrawRectangleRounded(bar, 1.0f, 6, SURFACE2);
    if (token->has_window && token->window_frac > 0.0f) {
        DrawRectangleRounded((Rectangle) {bar.x, bar.y, bar.width * fminf(1.0f, token->window_frac), bar.height},
                             1.0f, 6, ACCENT_TOKEN);
    }
}

void ui_draw_token(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const uint8_t tab = frame->tools->token_view;
    for (int i = 0; i < APP_TOKEN_VIEWS; ++i) {
        ui_draw_chip(view, ui_chip_left(APP_TOKEN_VIEWS, UI_TOKEN_CHIP_W, i), UI_CHIP_Y, UI_TOKEN_CHIP_W,
                     TOKEN_TABS[i], tab == i, ACCENT_TOKEN);
    }
    char hint[64];
    token_hint(frame, hint, sizeof(hint));
    const app_token_t *token = &frame->token;
    if (!token->valid) {
        text(view, UI_FONT_M, "--", GAME_WIDTH / 2.0f, TOKEN_NUMBER_Y + 24.0f, DIM, UI_ALIGN_CENTER);
        text(view, UI_FONT_S, hint, GAME_WIDTH / 2.0f, 230.0f, MUT, UI_ALIGN_CENTER);
        return;
    }
    const app_token_view_t *usage = &token->views[tab < APP_TOKEN_VIEWS ? tab : 0];
    draw_big_number(view, usage->total);
    draw_split(view, usage);
    draw_days(view, token);
    draw_window(view, token);
    text(view, UI_FONT_S, hint, GAME_WIDTH / 2.0f, TOKEN_STATUS_Y, DIM, UI_ALIGN_CENTER);
}
