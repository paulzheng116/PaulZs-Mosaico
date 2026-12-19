// SPDX-License-Identifier: Apache-2.0
#include "private/app_ui_view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "private/app_ui_layout.h"
#include "private/app_ui_view_apps.h"
#include "private/game_config.h"

enum {
    PIX = 9,                     /* Pixel icons are 9x9 (AI Passport set). */
    TILE_ICON_PX = 10,
    MINI_GAP_PX = 6,
    TILE_LABEL_Y = 146,
    PAGE_DOT_Y = 464, PAGE_DOT_R = 4, PAGE_DOT_GAP = 16,
    FADE_MS = 160,
    FLOAT_LIFE_MS = 700, FLOAT_RISE_PX = 50, FLOAT_TOP = 236, FLOAT_SIDE_PX = 132,
    FISH_PX = 20, FISH_CY = 268, FISH_BOUNCE_MS = 120,
    CLOCK_DATE_Y = 52, CLOCK_TIME_Y = 84, CLOCK_RULE_Y = 250,
    WX_ICON_X = 70, WX_ICON_Y = 288, WX_ICON_PX = 9, WX_TEXT_X = 186,
    STATUS_Y = 404,
    MINUTE_S = 60,
    REEL_VISIBLE_ROWS = 5,
    REEL_MARK_PX = 14,
    LEVER_DOWN_MS = 140, LEVER_UP_MS = 260, LEVER_KNOB_R = 16, LEVER_ROD_PX = 6,
    LEVER_BASE_Y = 300, LEVER_BASE_W = 26, LEVER_BASE_H = 44,
};
#define TILE_ROUNDNESS 0.16f
#define TILE_BG_SHARE 0.16f
#define TILE_PRESSED_SHARE 0.28f
#define TILE_PRESS_INSET 6.0f

static const Color FG = UI_COLOR_FG;
static const Color MUT = UI_COLOR_MUT;
static const Color DIM = UI_COLOR_DIM;
static const Color SURFACE1 = UI_COLOR_SURFACE1;
static const Color SURFACE2 = UI_COLOR_SURFACE2;
static const Color SURFACE3 = UI_COLOR_SURFACE3;
static const Color INK = UI_COLOR_INK;
static const Color ACCENT_PET = UI_ACCENT_PET;
static const Color ACCENT_CLOCK = UI_ACCENT_CLOCK;
static const Color ACCENT_POMO = UI_ACCENT_POMO;
static const Color ACCENT_BREAK = UI_ACCENT_BREAK;
static const Color ACCENT_FISH = UI_ACCENT_FISH;
static const Color ACCENT_EAT = UI_ACCENT_EAT;

static const char *const CITY = "深圳·南山";
static const char *const TILE_LABELS[APP_SHELL_TILES] = {
    "Potato", "时钟", "番茄钟", "敲木鱼", "吃什么", "摇骰子", "节奏鼓垫", "舒尔特方格",
    "计时器", "Grok", "喝水提醒", "Token 用量", "打地鼠", "2048", "倾斜迷宫",
};

typedef const char *pixel_icon_t[PIX];
static const pixel_icon_t ICON_POMO = {"....#....", "..#.#.#..", "...###...", ".##.#.##.", "#########",
                                       "#########", "#########", ".#######.", "..#####.."};
static const pixel_icon_t ICON_FISH = {".......##", ".......##", "......#..", "..####...", ".######..",
                                       "########.", "########.", "#.....##.", ".######.."};
static const pixel_icon_t ICON_EAT = {".......#.", "......#.#", ".....#.#.", "....#.#..", "#########",
                                      "#########", ".#######.", "..#####..", "...###..."};
static const pixel_icon_t ICON_DICE = {".#######.", "#########", "##.###.##", "#########", "####.####",
                                       "#########", "##.###.##", "#########", ".#######."};
static const pixel_icon_t ICON_DRUM = {".........", "..#####..", ".#.....#.", "#########", "#.#.#.#.#",
                                       "#.#.#.#.#", "#.#.#.#.#", ".#######.", "........."};
static const pixel_icon_t ICON_SCHULTE = {"##.###.##", "##.###.##", ".........", "##.###.##", "##.###.##",
                                          "##.###.##", ".........", "##.###.##", "##.###.##"};
static const pixel_icon_t ICON_TIMER = {"...###...", "....#....", "..#####..", ".#.....#.", "#...#...#",
                                        "#...#...#", "#....##.#", ".#.....#.", "..#####.."};
static const pixel_icon_t ICON_GROK = {".#######.", "#########", "#########", "##.#.#.##", "#########",
                                       ".#######.", "..##.....", ".##......", "#........"};
static const pixel_icon_t ICON_WATER = {"....#....", "....#....", "...###...", "..#####..", ".#######.",
                                        ".#.#####.", ".##.####.", "..#####..", "...###..."};
static const pixel_icon_t ICON_TOKEN = {".......##", ".......##", "....##.##", "....##.##", ".##.##.##",
                                        ".##.##.##", ".##.##.##", ".........", "#########"};
static const pixel_icon_t ICON_MOLE = {"...###...", "..#####..", ".##.#.##.", ".#######.", ".###.###.",
                                       ".#######.", ".........", "#########", ".#######."};
static const pixel_icon_t ICON_MAZE = {"#########", "#.......#", "#.#####.#", "#.#...#.#", "#.#.#.#.#",
                                       "#...#...#", "#####.###", "#.......#", "####.####"};
static const pixel_icon_t WX_ICONS[APP_WX_KINDS] = {
    [APP_WX_SUN] = {"....#....", ".#.....#.", "...###...", "..#####..", "#.#####.#",
                    "..#####..", "...###...", ".#.....#.", "....#...."},
    [APP_WX_PARTLY] = {"...#.....", ".#.#.#...", "..###....", "#####....", "..##..##.",
                       ".#..#####", "...######", "..#######", "...######"},
    [APP_WX_CLOUD] = {".........", ".........", "...##....", "..####.#.", ".#######.",
                      "#########", "#########", ".#######.", "........."},
    [APP_WX_RAIN] = {"...##....", "..####.#.", ".#######.", "#########", ".#######.",
                     ".........", ".#..#..#.", "#..#..#..", "........."},
};

static uint32_t fnv1a(const char *text)
{
    uint32_t hash = 2166136261U;
    for (; *text; ++text) {
        hash = (hash ^ (uint8_t)*text) * 16777619U;
    }
    return hash;
}

int app_ui_view_init(app_ui_view_t *view)
{
    if (!view) {
        return -1;
    }
    memset(view, 0, sizeof(*view));
    view->next_side = 1;
    if (ui_text_init(&view->text) != 0) {
        return -1;
    }
    view->icons = raylib_lite_atlas_load("ui_icon.atlas");
    if (!view->icons.texture.id ||
            raylib_lite_atlas_get_frame_copy(view->icons, fnv1a("icon_potato"),
                                             &view->potato_icon) != RAYLIB_LITE_OK) {
        app_ui_view_close(view);
        return -1;
    }
    view->lock = raylib_lite_atlas_load("lock.atlas");
    if (!view->lock.texture.id ||
            raylib_lite_atlas_get_frame_copy(view->lock, fnv1a("lock_avatar"), &view->avatar) != RAYLIB_LITE_OK) {
        app_ui_view_close(view);
        return -1;
    }
    return 0;
}

void app_ui_view_close(app_ui_view_t *view)
{
    if (!view) {
        return;
    }
    ui_text_close(&view->text);
    if (view->icons.texture.id) {
        raylib_lite_atlas_unload(view->icons);
    }
    if (view->lock.texture.id) {
        raylib_lite_atlas_unload(view->lock);
    }
    memset(view, 0, sizeof(*view));
}

void app_ui_view_step(app_ui_view_t *view, const app_ui_frame_t *frame, uint16_t tick_hz)
{
    if (!view || !frame || !tick_hz) {
        return;
    }
    if (frame->shell.scene_seq != view->scene_seq_seen) {
        view->scene_seq_seen = frame->shell.scene_seq;
        view->fade_ticks = (uint16_t)(FADE_MS * tick_hz / 1000U);
    } else if (view->fade_ticks) {
        --view->fade_ticks;
    }
    if (frame->tools && frame->tools->fish_hit_seq != view->fish_seq_seen) {
        view->fish_seq_seen = frame->tools->fish_hit_seq;
        for (int i = 0; i < UI_VIEW_FLOATS; ++i) {
            if (!view->floats[i].alive) {
                view->floats[i] = (app_ui_float_t) {.alive = true, .side = view->next_side};
                view->next_side = (int8_t)-view->next_side;
                break;
            }
        }
    }
    const uint16_t life = (uint16_t)(FLOAT_LIFE_MS * tick_hz / 1000U);
    for (int i = 0; i < UI_VIEW_FLOATS; ++i) {
        if (view->floats[i].alive && ++view->floats[i].age >= life) {
            view->floats[i].alive = false;
        }
    }
}

static Color mix(Color color, float share)
{
    return (Color) {(uint8_t)(color.r * share), (uint8_t)(color.g * share),
                    (uint8_t)(color.b * share), 255};
}

static void draw_pixels(const pixel_icon_t icon, float left, float top, float px, Color color)
{
    for (int row = 0; row < PIX; ++row) {
        for (int col = 0; col < PIX; ++col) {
            if (icon[row][col] == '#') {
                DrawRectangle((int)(left + col * px), (int)(top + row * px),
                              (int)(px + 0.5f), (int)(px + 0.5f), color);
            }
        }
    }
}

static void text(const app_ui_view_t *view, ui_font_t font, const char *utf8, float x, float top,
                 Color color, ui_align_t align)
{
    ui_text_draw(&view->text, font, utf8, x, top, color, align);
}

static void format_mmss(char *out, size_t size, int64_t ms)
{
    const long seconds = (long)((ms + 999) / 1000);   /* Round up like a countdown. */
    snprintf(out, size, "%02ld:%02ld", seconds / MINUTE_S, seconds % MINUTE_S);
}

static void weather_line(const app_ui_frame_t *frame, char *out, size_t size)
{
    if (frame->weather.valid) {
        snprintf(out, size, "%s %d°", app_weather_text(frame->weather.wmo_code), frame->weather.temp_c);
    } else if (frame->net == APP_NET_NO_CONFIG) {
        snprintf(out, size, "%s", "未配置 Wi-Fi");
    } else if (frame->net == APP_NET_CONNECTING) {
        snprintf(out, size, "%s", "正在联网…");
    } else {
        snprintf(out, size, "%s", "暂无天气");
    }
}

/* ---- Home ------------------------------------------------------------- */

static Color tile_accent(int tile)
{
    switch (app_shell_tile_scene(tile)) {
    case APP_SCENE_PET: return ACCENT_PET;
    case APP_SCENE_CLOCK: return ACCENT_CLOCK;
    case APP_SCENE_POMO: return ACCENT_POMO;
    case APP_SCENE_FISH: return ACCENT_FISH;
    case APP_SCENE_DICE: return (Color)UI_ACCENT_DICE;
    case APP_SCENE_DRUM: return (Color)UI_ACCENT_DRUM;
    case APP_SCENE_SCHULTE: return (Color)UI_ACCENT_SCHULTE;
    case APP_SCENE_TIMER: return (Color)UI_ACCENT_TIMER;
    case APP_SCENE_GROK: return (Color)UI_ACCENT_GROK;
    case APP_SCENE_WATER: return (Color)UI_ACCENT_WATER;
    case APP_SCENE_TOKEN: return (Color)UI_ACCENT_TOKEN;
    case APP_SCENE_MOLE: return (Color)UI_ACCENT_MOLE;
    case APP_SCENE_2048: return (Color)UI_ACCENT_2048;
    case APP_SCENE_MAZE: return (Color)UI_ACCENT_MAZE;
    default: return ACCENT_EAT;
    }
}

static const char *const *tile_icon(app_scene_t scene)
{
    switch (scene) {
    case APP_SCENE_POMO: return ICON_POMO;
    case APP_SCENE_FISH: return ICON_FISH;
    case APP_SCENE_DICE: return ICON_DICE;
    case APP_SCENE_DRUM: return ICON_DRUM;
    case APP_SCENE_SCHULTE: return ICON_SCHULTE;
    case APP_SCENE_TIMER: return ICON_TIMER;
    case APP_SCENE_GROK: return ICON_GROK;
    case APP_SCENE_WATER: return ICON_WATER;
    case APP_SCENE_TOKEN: return ICON_TOKEN;
    case APP_SCENE_MOLE: return ICON_MOLE;
    case APP_SCENE_MAZE: return ICON_MAZE;
    default: return ICON_EAT;
    }
}

static void draw_tile_content(const app_ui_view_t *view, const app_ui_frame_t *frame, int tile,
                              float x, float y)
{
    const Color accent = tile_accent(tile);
    const float cx = x + APP_SHELL_TILE_PX / 2.0f;
    const float icon_left = cx - PIX * TILE_ICON_PX / 2.0f;
    const float icon_top = y + 34.0f;
    char line[32];
    switch (app_shell_tile_scene(tile)) {
    case APP_SCENE_PET: {
        const Rectangle src = view->potato_icon.source;
        const Rectangle dest = {cx - src.width / 2.0f, y + 6.0f, src.width, src.height};
        DrawTexturePro(view->icons.texture, src, dest, (Vector2) {0.0f, 0.0f}, 0.0f, WHITE);
        break;
    }
    case APP_SCENE_CLOCK:
        if (frame->clock.valid) {
            snprintf(line, sizeof(line), "%02u:%02u", frame->clock.hour, frame->clock.minute);
        } else {
            snprintf(line, sizeof(line), "%s", "--:--");
        }
        text(view, UI_FONT_L, line, cx, y + 26.0f, FG, UI_ALIGN_CENTER);
        weather_line(frame, line, sizeof(line));
        text(view, UI_FONT_S, line, cx, y + 100.0f, accent, UI_ALIGN_CENTER);
        break;
    case APP_SCENE_POMO: {
        const app_pomo_t *pomo = &frame->tools->pomo;
        if (!app_pomo_fresh(pomo, frame->now_ms)) {
            format_mmss(line, sizeof(line), app_pomo_left_ms(pomo, frame->now_ms));
            text(view, UI_FONT_L, line, cx, y + 40.0f,
                 pomo->mode == APP_POMO_BREAK ? ACCENT_BREAK : accent, UI_ALIGN_CENTER);
        } else {
            draw_pixels(ICON_POMO, icon_left, icon_top, TILE_ICON_PX, accent);
        }
        break;
    }
    case APP_SCENE_2048: {
        /* A tiny board: four tiles in the game's own colours. */
        static const Color MINI[4] = {UI_ACCENT_DICE, UI_ACCENT_POMO, UI_ACCENT_FISH, UI_ACCENT_EAT};
        static const char *const MINI_LABELS[4] = {"2", "4", "8", "16"};
        const float side = PIX * TILE_ICON_PX;
        const float cell = (side - MINI_GAP_PX) / 2.0f;
        for (int i = 0; i < 4; ++i) {
            const float tx = icon_left + (float)(i % 2) * (cell + MINI_GAP_PX);
            const float ty = icon_top + (float)(i / 2) * (cell + MINI_GAP_PX);
            DrawRectangleRounded((Rectangle) {tx, ty, cell, cell}, 0.16f, 6, MINI[i]);
            text(view, UI_FONT_S, MINI_LABELS[i], tx + cell / 2.0f,
                 ty + (cell - ui_text_line_px(UI_FONT_S)) / 2.0f, INK, UI_ALIGN_CENTER);
        }
        break;
    }
    default:
        draw_pixels(tile_icon(app_shell_tile_scene(tile)), icon_left, icon_top, TILE_ICON_PX, accent);
        break;
    }
    text(view, UI_FONT_M, TILE_LABELS[tile], cx, y + TILE_LABEL_Y, FG, UI_ALIGN_CENTER);
}

static void draw_home(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    for (int tile = 0; tile < APP_SHELL_TILES; ++tile) {
        float x = 0.0f;
        float y = 0.0f;
        app_shell_tile_origin(tile, frame->shell.page_pos, &x, &y);
        if (x >= GAME_WIDTH || x + APP_SHELL_TILE_PX <= 0.0f) {
            continue;
        }
        const bool pressed = frame->shell.pressed_tile == tile;
        const float inset = pressed ? TILE_PRESS_INSET : 0.0f;
        const Rectangle rect = {x + inset, y + inset, APP_SHELL_TILE_PX - 2.0f * inset,
                                APP_SHELL_TILE_PX - 2.0f * inset};
        DrawRectangleRounded(rect, TILE_ROUNDNESS, 10,
                             mix(tile_accent(tile), pressed ? TILE_PRESSED_SHARE : TILE_BG_SHARE));
        draw_tile_content(view, frame, tile, x, y);
    }
    const float left = GAME_WIDTH / 2.0f - (APP_SHELL_PAGES - 1) * PAGE_DOT_GAP / 2.0f;
    const int active = (int)(frame->shell.page_pos + 0.5f);
    for (int page = 0; page < APP_SHELL_PAGES; ++page) {
        DrawCircle((int)(left + page * PAGE_DOT_GAP), PAGE_DOT_Y, PAGE_DOT_R, page == active ? FG : DIM);
    }
}

/* ---- Clock & weather -------------------------------------------------- */

static void draw_clock(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    char line[48];
    const app_clock_t *clock = &frame->clock;
    if (clock->valid) {
        snprintf(line, sizeof(line), "%u月%u日 星期%s", clock->month, clock->day,
                 app_weekday_text(clock->weekday));
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, CLOCK_DATE_Y, MUT, UI_ALIGN_CENTER);
        snprintf(line, sizeof(line), "%02u:%02u", clock->hour, clock->minute);
        text(view, UI_FONT_XL, line, GAME_WIDTH / 2.0f, CLOCK_TIME_Y, FG, UI_ALIGN_CENTER);
    } else {
        text(view, UI_FONT_S, "等待联网对时", GAME_WIDTH / 2.0f, CLOCK_DATE_Y, MUT, UI_ALIGN_CENTER);
        text(view, UI_FONT_XL, "--:--", GAME_WIDTH / 2.0f, CLOCK_TIME_Y, DIM, UI_ALIGN_CENTER);
    }
    DrawRectangle(60, CLOCK_RULE_Y, GAME_WIDTH - 120, 2, SURFACE3);

    const app_weather_t *wx = &frame->weather;
    const app_wx_kind_t kind = wx->valid ? app_weather_kind(wx->wmo_code) : APP_WX_CLOUD;
    draw_pixels(WX_ICONS[kind], WX_ICON_X, WX_ICON_Y, WX_ICON_PX, wx->valid ? ACCENT_CLOCK : DIM);
    weather_line(frame, line, sizeof(line));
    text(view, UI_FONT_M, line, WX_TEXT_X, 276.0f, wx->valid ? FG : MUT, UI_ALIGN_LEFT);
    if (wx->valid) {
        snprintf(line, sizeof(line), "最高 %d°  最低 %d°", wx->high_c, wx->low_c);
        text(view, UI_FONT_S, line, WX_TEXT_X, 330.0f, MUT, UI_ALIGN_LEFT);
    }
    text(view, UI_FONT_S, CITY, WX_TEXT_X, 364.0f, DIM, UI_ALIGN_LEFT);

    line[0] = '\0';
    const unsigned minutes = wx->age_s / MINUTE_S;
    if (frame->refreshing) {
        snprintf(line, sizeof(line), "%s", "刷新中…");
    } else if (wx->valid && frame->net == APP_NET_OFFLINE) {
        snprintf(line, sizeof(line), "未联网 · %u 分钟前", minutes);
    } else if (wx->valid) {
        if (minutes == 0) {
            snprintf(line, sizeof(line), "%s", "刚刚更新");
        } else {
            snprintf(line, sizeof(line), "%u 分钟前更新", minutes);
        }
    }
    text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, STATUS_Y, DIM, UI_ALIGN_CENTER);
}

/* ---- Pomodoro --------------------------------------------------------- */

static void draw_step_button(float cx, float cy, bool plus, bool enabled)
{
    const Color glyph = enabled ? FG : DIM;
    DrawCircle((int)cx, (int)cy, UI_POMO_BTN_R, SURFACE2);
    DrawRectangle((int)cx - 8, (int)cy - 2, 16, 4, glyph);
    if (plus) {
        DrawRectangle((int)cx - 2, (int)cy - 8, 4, 16, glyph);
    }
}

static void draw_pomo(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_pomo_t *pomo = &frame->tools->pomo;
    const int64_t left = app_pomo_left_ms(pomo, frame->now_ms);
    const int64_t full = app_pomo_full_ms(pomo);
    const bool fresh = app_pomo_fresh(pomo, frame->now_ms);
    const bool focus = pomo->mode == APP_POMO_FOCUS;
    const Color accent = focus ? ACCENT_POMO : ACCENT_BREAK;
    char line[40];

    snprintf(line, sizeof(line), "%s %u 分钟", focus ? "专注" : "休息",
             (unsigned)(full / 1000 / MINUTE_S));
    text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, 20.0f, MUT, UI_ALIGN_CENTER);

    const int lit = full > 0 ? (int)((left * UI_POMO_DOTS + full - 1) / full) : 0;
    for (int i = 0; i < UI_POMO_DOTS; ++i) {
        const float angle = (float)(i * 2.0 * 3.14159265358979 / UI_POMO_DOTS - 3.14159265358979 / 2.0);
        const float px = UI_POMO_CX + UI_POMO_DIAL_R * cosf(angle);
        const float py = UI_POMO_CY + UI_POMO_DIAL_R * sinf(angle);
        DrawCircle((int)px, (int)py, i % 5 == 0 ? 5.0f : 3.5f, i < lit ? accent : SURFACE3);
    }
    format_mmss(line, sizeof(line), left);
    text(view, UI_FONT_L, line, UI_POMO_CX, UI_POMO_CY - 44.0f, FG, UI_ALIGN_CENTER);
    const char *state = fresh ? "点一下开始" : pomo->run ? (focus ? "专注中" : "休息中") : "已暂停 · 点一下继续";
    text(view, UI_FONT_S, state, UI_POMO_CX, UI_POMO_CY + 34.0f, pomo->run ? accent : MUT, UI_ALIGN_CENTER);

    if (fresh && focus) {
        draw_step_button(UI_POMO_MINUS_X, UI_POMO_CY, false, pomo->len_min > 15);
        draw_step_button(UI_POMO_PLUS_X, UI_POMO_CY, true, pomo->len_min < 60);
    }
    if (!pomo->run && !fresh) {
        const Rectangle pill = {UI_POMO_GIVEUP_X, UI_POMO_GIVEUP_Y, UI_POMO_GIVEUP_W, UI_POMO_GIVEUP_H};
        DrawRectangleRounded(pill, 0.5f, 8, SURFACE2);
        text(view, UI_FONT_S, "放弃", GAME_WIDTH / 2.0f, UI_POMO_GIVEUP_Y + 8.0f, MUT, UI_ALIGN_CENTER);
    } else if (pomo->done) {
        snprintf(line, sizeof(line), "已完成 %u 个", (unsigned)pomo->done);
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, STATUS_Y, DIM, UI_ALIGN_CENTER);
    }
}

/* ---- Wooden fish ------------------------------------------------------ */

static void format_count(char *out, size_t size, uint32_t value)
{
    char digits[16];
    const int length = snprintf(digits, sizeof(digits), "%lu", (unsigned long)value);
    size_t pos = 0;
    for (int i = 0; i < length && pos + 2 < size; ++i) {
        if (i > 0 && (length - i) % 3 == 0) {
            out[pos++] = ',';
        }
        out[pos++] = digits[i];
    }
    out[pos] = '\0';
}

static void draw_fish(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_ui_scenes_t *tools = frame->tools;
    char line[32];
    text(view, UI_FONT_S, "功德", GAME_WIDTH / 2.0f, 30.0f, MUT, UI_ALIGN_CENTER);
    format_count(line, sizeof(line), tools->fish.count);
    text(view, UI_FONT_L, line, GAME_WIDTH / 2.0f, 60.0f, FG, UI_ALIGN_CENTER);

    const int64_t since = frame->now_ms - tools->fish_hit_ms;
    float px = FISH_PX;
    if (tools->fish_hit_seq && since >= 0 && since < FISH_BOUNCE_MS) {
        px *= 0.9f + 0.1f * (float)since / FISH_BOUNCE_MS;
    }
    const float size = PIX * px;
    draw_pixels(ICON_FISH, GAME_WIDTH / 2.0f - size / 2.0f, FISH_CY - size / 2.0f, px, ACCENT_FISH);

    const float life = (float)FLOAT_LIFE_MS * GAME_TICK_HZ / 1000.0f;
    for (int i = 0; i < UI_VIEW_FLOATS; ++i) {
        const app_ui_float_t *f = &view->floats[i];
        if (!f->alive) {
            continue;
        }
        const float t = f->age / life;
        Color color = ACCENT_FISH;
        color.a = (uint8_t)(255.0f * (1.0f - t));
        text(view, UI_FONT_S, "功德 +1", GAME_WIDTH / 2.0f + f->side * FLOAT_SIDE_PX,
             FLOAT_TOP - FLOAT_RISE_PX * t, color, UI_ALIGN_CENTER);
    }
    const uint32_t combo = app_fish_combo(&tools->fish, frame->now_ms);
    if (combo >= APP_FISH_COMBO_SHOW_MIN) {
        snprintf(line, sizeof(line), "连击 x%lu", (unsigned long)combo);
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, STATUS_Y, ACCENT_FISH, UI_ALIGN_CENTER);
    }
}

/* ---- What to eat: slot-machine reel ----------------------------------- */

/* Knob height of the lever: snaps down on a spin, then springs back. */
static float lever_knob_y(int64_t since_ms)
{
    const float top = UI_EAT_LEVER_TOP;
    if (since_ms < 0 || since_ms >= LEVER_DOWN_MS + LEVER_UP_MS) {
        return top;
    }
    if (since_ms < LEVER_DOWN_MS) {
        return top + UI_EAT_LEVER_PULL * (float)since_ms / LEVER_DOWN_MS;
    }
    const float back = (float)(since_ms - LEVER_DOWN_MS) / LEVER_UP_MS;
    return top + UI_EAT_LEVER_PULL * (1.0f - back) * (1.0f - back);
}

static void draw_lever(const app_ui_frame_t *frame)
{
    const app_ui_scenes_t *tools = frame->tools;
    const float since = tools->eat_pull_ms ? (float)(frame->now_ms - tools->eat_pull_ms) : -1.0f;
    const float knob = lever_knob_y((int64_t)since);
    const float x = UI_EAT_LEVER_X;
    DrawLineEx((Vector2) {x, LEVER_BASE_Y}, (Vector2) {x, knob}, LEVER_ROD_PX, SURFACE3);
    const Rectangle base = {x - LEVER_BASE_W / 2.0f, LEVER_BASE_Y, LEVER_BASE_W, LEVER_BASE_H};
    DrawRectangleRounded(base, 0.4f, 6, SURFACE2);
    DrawCircle((int)x, (int)knob, LEVER_KNOB_R, ACCENT_EAT);
}

static void draw_eat(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_eat_t *eat = &frame->tools->eat;
    for (int meal = 0; meal < APP_EAT_MEALS; ++meal) {
        ui_draw_chip(view, ui_chip_left(APP_EAT_MEALS, UI_EAT_CHIP_W, meal), UI_CHIP_Y, UI_EAT_CHIP_W,
                     app_eat_meal_name((app_eat_meal_t)meal), eat->meal == (app_eat_meal_t)meal,
                     ACCENT_EAT);
    }
    const Rectangle reel = {UI_EAT_REEL_X, UI_EAT_REEL_Y, UI_EAT_REEL_W, UI_EAT_REEL_H};
    DrawRectangleRounded(reel, 0.10f, 10, SURFACE1);
    const bool landed = !eat->spinning && eat->dish >= 0;
    const float cx = reel.x + reel.width / 2.0f;
    const float cy = reel.y + reel.height / 2.0f;
    DrawRectangle((int)reel.x, (int)(cy - UI_EAT_ROW_H / 2.0f), (int)reel.width, UI_EAT_ROW_H,
                  landed ? mix(ACCENT_EAT, TILE_BG_SHARE) : SURFACE2);

    /* Dish j sits (pos - j) rows below the payline, so a growing position
     * rolls the reel downwards. Rows fade towards the window edges. */
    const int count = app_eat_dish_count(eat->meal);
    const float pos = app_eat_reel_pos(eat);
    const int base = (int)floorf(pos);
    const float half = REEL_VISIBLE_ROWS / 2.0f;
    const float line = (float)ui_text_line_px(UI_FONT_M);
    BeginScissorMode((int)reel.x, (int)reel.y, (int)reel.width, (int)reel.height);
    for (int k = -(int)half - 1; k <= (int)half + 1; ++k) {
        const float rows = pos - (float)(base + k);
        const float dist = fabsf(rows) / half;
        if (dist >= 1.0f || count <= 0) {
            continue;
        }
        const int dish = ((base + k) % count + count) % count;
        const bool center = fabsf(rows) < 0.5f;
        Color color = landed && center ? ACCENT_EAT : FG;
        color.a = (uint8_t)(255.0f * (1.0f - 0.8f * dist));
        text(view, UI_FONT_M, app_eat_dish_name(eat->meal, dish), cx,
             cy + rows * UI_EAT_ROW_H - line / 2.0f, color, UI_ALIGN_CENTER);
    }
    EndScissorMode();

    /* Payline markers on both edges. */
    const float left = reel.x + 4.0f;
    const float right = reel.x + reel.width - 4.0f;
    const Color mark = eat->spinning || landed ? ACCENT_EAT : DIM;
    DrawTriangle((Vector2) {left, cy - REEL_MARK_PX}, (Vector2) {left, cy + REEL_MARK_PX},
                 (Vector2) {left + REEL_MARK_PX, cy}, mark);
    DrawTriangle((Vector2) {right, cy - REEL_MARK_PX}, (Vector2) {right - REEL_MARK_PX, cy},
                 (Vector2) {right, cy + REEL_MARK_PX}, mark);
    draw_lever(frame);
    if (!eat->spinning) {
        text(view, UI_FONT_S, eat->dish >= 0 ? "点一下换一个" : "点一下抽一个", cx, STATUS_Y - 6.0f,
             DIM, UI_ALIGN_CENTER);
    }
}

void app_ui_view_draw(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    ClearBackground(BLACK);
    if (!view || !frame || !frame->tools) {
        return;
    }
    switch (frame->shell.scene) {
    case APP_SCENE_HOME: draw_home(view, frame); break;
    case APP_SCENE_CLOCK: draw_clock(view, frame); break;
    case APP_SCENE_POMO: draw_pomo(view, frame); break;
    case APP_SCENE_FISH: draw_fish(view, frame); break;
    case APP_SCENE_EAT: draw_eat(view, frame); break;
    case APP_SCENE_DICE: ui_draw_dice(view, frame); break;
    case APP_SCENE_DRUM: ui_draw_drum(view, frame); break;
    case APP_SCENE_SCHULTE: ui_draw_schulte(view, frame); break;
    case APP_SCENE_TIMER: ui_draw_timer(view, frame); break;
    case APP_SCENE_GROK: ui_draw_grok(view, frame); break;
    case APP_SCENE_WATER: ui_draw_water(view, frame); break;
    case APP_SCENE_TOKEN: ui_draw_token(view, frame); break;
    case APP_SCENE_MOLE: ui_draw_mole(view, frame); break;
    case APP_SCENE_2048: ui_draw_2048(view, frame); break;
    case APP_SCENE_MAZE: ui_draw_maze(view, frame); break;
    default: break;
    }
}

void app_ui_view_draw_overlay(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    if (!view || !frame) {
        return;
    }
    if (frame->shell.scene == APP_SCENE_PET) {
        ui_draw_pet_chat(view, frame);
    }
    if (frame->shell.scene != APP_SCENE_HOME && frame->shell.scene != APP_SCENE_LOCK) {
        const float pull = frame->shell.edge_pull_px;
        const float rise = pull * 0.3f;
        const Rectangle bar = {(GAME_WIDTH - UI_HOME_BAR_W) / 2.0f, UI_HOME_BAR_Y - rise,
                               UI_HOME_BAR_W, UI_HOME_BAR_H};
        DrawRectangleRounded(bar, 1.0f, 6, pull > 0.0f ? FG : MUT);
    }
    if (view->fade_ticks) {
        const float total = (float)FADE_MS * GAME_TICK_HZ / 1000.0f;
        Color veil = BLACK;
        veil.a = (uint8_t)(255.0f * view->fade_ticks / total);
        DrawRectangle(0, 0, GAME_WIDTH, GAME_HEIGHT, veil);
    }
    if (frame->shell.lock_px < GAME_HEIGHT) {
        ui_draw_lock(view, frame);   /* Over the scene it slides off of. */
    }
    ui_draw_water_banner(view, frame);   /* Over everything, the lock screen included. */
}
