// SPDX-License-Identifier: Apache-2.0
#include "private/app_ui_view_apps.h"

#include <math.h>
#include <stdio.h>
#include "private/app_ui_layout.h"
#include "private/game_config.h"
#include "private/lock_qr.h"

enum {
    HINT_Y = 398,
    MS_PER_S = 1000,
    S_PER_MIN = 60,
    DICE_JITTER_CELLS = 1, DICE_HOP_CELLS = 3, DICE_TOTAL_Y = 334,
    DIE_GRID = 12,               /* Top face is 12 x 12 pixels; pips sit on a 3 x 3 grid of 2 x 2 cells. */
    DIE_SIDE_ROWS = 2,           /* Darker front face below it for depth. */
    DRUM_FLASH_MS = 180, DRUM_INSET_PX = 6, DRUM_HEAD_R = 34,
    MISS_FLASH_MS = 260,
    SCHULTE_HEAD_Y = 24,
    RING_BLINK_MS = 500,
    GROK_TITLE_Y = 26, GROK_RING_SIDES = 72, GROK_ICON = 9, GROK_ICON_PX = 6,
    GROK_BARS = 5, GROK_BAR_W = 12, GROK_BAR_GAP = 8, GROK_BAR_MIN = 10, GROK_BAR_MAX = 64,
    GROK_DOTS = 3,
    /* Pet-page chat pill (AI key conversation), top centre over the cat. */
    CHAT_PILL_TOP = 18, CHAT_PILL_H = 46, CHAT_PILL_PAD = 18, CHAT_MARK_W = 26, CHAT_GAP = 12,
    CHAT_NOTE_MS = 3000,
};
#define CHIP_ROUNDNESS 0.5f
#define PAD_IDLE_SHARE 0.22f

static const Color FG = UI_COLOR_FG;
static const Color MUT = UI_COLOR_MUT;
static const Color DIM = UI_COLOR_DIM;
static const Color SURFACE1 = UI_COLOR_SURFACE1;
static const Color SURFACE2 = UI_COLOR_SURFACE2;
static const Color SURFACE3 = UI_COLOR_SURFACE3;
static const Color INK = UI_COLOR_INK;
static const Color MISS = UI_COLOR_MISS;
static const Color ACCENT_DICE = UI_ACCENT_DICE;
static const Color ACCENT_SCHULTE = UI_ACCENT_SCHULTE;
static const Color ACCENT_TIMER = UI_ACCENT_TIMER;
static const Color ACCENT_GROK = UI_ACCENT_GROK;
static const Color PIP_RED = {214, 40, 40, 255};
static const Color DIE_SIDE = {168, 164, 158, 255};
/* Pad colours and labels in screen order (sounds follow UI_SOUND_DRUM_KICK). */
static const Color PAD_COLORS[UI_DRUM_PADS] = {
    UI_ACCENT_DRUM, UI_ACCENT_DICE, UI_ACCENT_EAT, UI_ACCENT_SOUND, UI_ACCENT_SCHULTE, UI_ACCENT_TIMER,
};
static const char *const PAD_LABELS[UI_DRUM_PADS] = {"底鼓", "军鼓", "踩镲", "拍手", "通鼓", "吊镲"};
static const char *const DICE_CHIPS[APP_DICE_MAX] = {"1 颗", "2 颗", "3 颗", "4 颗", "5 颗"};

/* Pixel size and die centres for each dice count (1..APP_DICE_MAX). */
typedef struct {
    uint8_t px;
    int16_t x[APP_DICE_MAX];
    int16_t y[APP_DICE_MAX];
} dice_layout_t;

static const dice_layout_t DICE_LAYOUTS[APP_DICE_MAX] = {
    {12, {240}, {210}},
    {10, {160, 320}, {210, 210}},
    {9, {114, 240, 366}, {210, 210, 210}},
    {7, {184, 296, 184, 296}, {152, 152, 268, 268}},
    {7, {136, 240, 344, 188, 292}, {152, 152, 152, 268, 268}},
};
static const char *const TIMER_TABS[APP_TIMER_MODES] = {"倒计时", "秒表"};

static Color mix(Color color, float share)
{
    return (Color) {(uint8_t)(color.r * share), (uint8_t)(color.g * share), (uint8_t)(color.b * share), 255};
}

static void text(const app_ui_view_t *view, ui_font_t font, const char *utf8, float x, float top,
                 Color color, ui_align_t align)
{
    ui_text_draw(&view->text, font, utf8, x, top, color, align);
}

void ui_draw_chip(const app_ui_view_t *view, int left, int top, int width, const char *label, bool on,
                  Color accent)
{
    const Rectangle chip = {(float)left, (float)top, (float)width, UI_CHIP_H};
    DrawRectangleRounded(chip, CHIP_ROUNDNESS, 8, on ? accent : SURFACE2);
    const float label_top = top + (UI_CHIP_H - ui_text_line_px(UI_FONT_S)) / 2.0f;
    text(view, UI_FONT_S, label, left + width / 2.0f, label_top, on ? INK : MUT, UI_ALIGN_CENTER);
}

/* ---- Dice ------------------------------------------------------------- */

/* Horizontal run of pixel cells [c0, c1] on grid row @p row. */
static void pixel_run(int left, int top, int px, int row, int c0, int c1, Color color)
{
    DrawRectangle(left + c0 * px, top + row * px, (c1 - c0 + 1) * px, px, color);
}

static float snap(float value, int px)
{
    return (float)px * roundf(value / (float)px);
}

/* Pixel-art die: chamfered 12 x 12 top face, a two-row front face and square
 * pips. The one is a big round pip; one and four are red as on Chinese dice. */
static void draw_pixel_die(int left, int top, int px, uint8_t face)
{
    /* Pip slots on a 3x3 grid, row-major, bit 8 = top-left; each face lists its slots. */
    static const uint16_t FACE_SLOTS[APP_DICE_FACES + 1] = {
        0, 0x010, 0x101, 0x111, 0x145, 0x155, 0x16D,
    };
    const int last = DIE_GRID - 1;
    pixel_run(left, top, px, 0, 1, last - 1, FG);
    for (int row = 1; row < DIE_GRID; ++row) {
        pixel_run(left, top, px, row, 0, last, FG);
    }
    for (int row = DIE_GRID; row < DIE_GRID + DIE_SIDE_ROWS; ++row) {
        const int inset = row == DIE_GRID + DIE_SIDE_ROWS - 1 ? 1 : 0;
        pixel_run(left, top, px, row, inset, last - inset, DIE_SIDE);
    }
    const Color pip = face == 1 || face == 4 ? PIP_RED : INK;
    if (face == 1) {
        /* 6 x 6 round pip in the centre (corner cells cut). */
        pixel_run(left, top, px, 3, 4, 7, pip);
        for (int row = 4; row <= 7; ++row) {
            pixel_run(left, top, px, row, 3, 8, pip);
        }
        pixel_run(left, top, px, 8, 4, 7, pip);
        return;
    }
    const uint16_t slots = face <= APP_DICE_FACES ? FACE_SLOTS[face] : 0;
    for (int slot = 0; slot < 9; ++slot) {
        if (slots & (1U << (8 - slot))) {
            const int col = 2 + (slot % 3) * 3;   /* Cells 2-3, 5-6, 8-9: equal margins. */
            const int row = 2 + (slot / 3) * 3;
            pixel_run(left, top, px, row, col, col + 1, pip);
            pixel_run(left, top, px, row + 1, col, col + 1, pip);
        }
    }
}

void ui_draw_dice(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_dice_t *dice = &frame->tools->dice;
    for (int i = 0; i < APP_DICE_MAX; ++i) {
        ui_draw_chip(view, ui_chip_left(APP_DICE_MAX, UI_DICE_CHIP_W, i), UI_CHIP_Y, UI_DICE_CHIP_W,
                     DICE_CHIPS[i], dice->count == i + 1, ACCENT_DICE);
    }
    const dice_layout_t *layout = &DICE_LAYOUTS[dice->count - 1];
    const int px = layout->px;
    const int width = DIE_GRID * px;
    const int height = (DIE_GRID + DIE_SIDE_ROWS) * px;
    const float t = (float)(frame->now_ms - dice->start_ms);
    for (int i = 0; i < dice->count; ++i) {
        const int left = layout->x[i] - width / 2;
        const int top = layout->y[i] - height / 2;
        /* Ground shadow stays put while the die hops. */
        pixel_run(left, top, px, DIE_GRID + DIE_SIDE_ROWS, 1, DIE_GRID - 2, SURFACE2);
        float dx = 0.0f;
        float dy = 0.0f;
        if (dice->rolling) {
            /* Tumble: side-to-side jitter and a bouncing hop, out of phase per
             * die, moved in whole cells to keep the pixel-art look (a one-cell
             * jitter never makes neighbours overlap). */
            dx = snap((float)(DICE_JITTER_CELLS * px) * sinf(t * 0.045f + (float)i * 2.1f), px);
            dy = -snap((float)(DICE_HOP_CELLS * px) * fabsf(sinf(t * 0.012f + (float)i * 1.3f)), px);
        }
        draw_pixel_die(left + (int)dx, top + (int)dy, px, dice->face[i]);
    }
    char line[24];
    if (dice->count > 1 && dice->rolled && !dice->rolling) {
        snprintf(line, sizeof(line), "合计 %u", (unsigned)app_dice_total(dice));
        text(view, UI_FONT_M, line, GAME_WIDTH / 2.0f, DICE_TOTAL_Y, ACCENT_DICE, UI_ALIGN_CENTER);
    }
    if (!dice->rolling) {
        text(view, UI_FONT_S, "点一下或摇一摇", GAME_WIDTH / 2.0f, HINT_Y, DIM, UI_ALIGN_CENTER);
    }
}

/* ---- Drum pads -------------------------------------------------------- */

void ui_draw_drum(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const float label_px = (float)ui_text_line_px(UI_FONT_S);
    for (int pad = 0; pad < UI_DRUM_PADS; ++pad) {
        const float left = UI_DRUM_X + (float)(pad % UI_DRUM_COLS) * (UI_DRUM_W + UI_DRUM_GAP);
        const float top = UI_DRUM_Y + (float)(pad / UI_DRUM_COLS) * (UI_DRUM_H + UI_DRUM_GAP);
        const int64_t hit = frame->tools->drum_hit_ms[pad];
        const int64_t since = frame->now_ms - hit;
        const float flash = hit && since >= 0 && since < DRUM_FLASH_MS ? 1.0f - (float)since / DRUM_FLASH_MS
                                                                       : 0.0f;
        const float inset = DRUM_INSET_PX * flash;
        const Color color = PAD_COLORS[pad];
        const Rectangle rect = {left + inset, top + inset, UI_DRUM_W - 2.0f * inset, UI_DRUM_H - 2.0f * inset};
        DrawRectangleRounded(rect, 0.18f, 10, mix(color, PAD_IDLE_SHARE + (1.0f - PAD_IDLE_SHARE) * flash));
        const float cx = left + UI_DRUM_W / 2.0f;
        DrawCircle((int)cx, (int)(top + UI_DRUM_H * 0.42f), DRUM_HEAD_R * (1.0f + 0.25f * flash),
                   flash > 0.0f ? FG : mix(color, 0.5f));
        text(view, UI_FONT_S, PAD_LABELS[pad], cx, top + UI_DRUM_H - label_px - 18.0f,
             flash > 0.5f ? INK : FG, UI_ALIGN_CENTER);
    }
}

/* ---- Schulte grid ----------------------------------------------------- */

static void format_seconds(char *out, size_t size, uint32_t ms)
{
    snprintf(out, size, "%lu.%lu", (unsigned long)(ms / MS_PER_S), (unsigned long)(ms % MS_PER_S / 100U));
}

static void draw_schulte_result(const app_ui_view_t *view, const app_schulte_t *grid, int64_t now_ms)
{
    const Rectangle card = {64.0f, 132.0f, 352.0f, 220.0f};
    DrawRectangleRounded(card, 0.12f, 10, SURFACE2);
    const float cx = GAME_WIDTH / 2.0f;
    char line[32];
    text(view, UI_FONT_S, "本局用时（秒）", cx, card.y + 22.0f, MUT, UI_ALIGN_CENTER);
    format_seconds(line, sizeof(line), app_schulte_elapsed_ms(grid, now_ms));
    text(view, UI_FONT_L, line, cx, card.y + 58.0f, FG, UI_ALIGN_CENTER);
    if (grid->new_best) {
        snprintf(line, sizeof(line), "%s", "新纪录！");
    } else {
        char best[16];
        format_seconds(best, sizeof(best), grid->best_ms);
        snprintf(line, sizeof(line), "最佳 %s 秒", best);
    }
    text(view, UI_FONT_S, line, cx, card.y + 140.0f, grid->new_best ? ACCENT_SCHULTE : MUT, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, "点一下再来一局", cx, card.y + 178.0f, DIM, UI_ALIGN_CENTER);
}

void ui_draw_schulte(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_schulte_t *grid = &frame->tools->schulte;
    char line[32];
    /* Header: next number on the left, time or best on the right. */
    text(view, UI_FONT_S, "下一个", UI_SCHULTE_X, SCHULTE_HEAD_Y, MUT, UI_ALIGN_LEFT);
    if (grid->next <= APP_SCHULTE_CELLS) {
        snprintf(line, sizeof(line), "%u", (unsigned)grid->next);
        text(view, UI_FONT_M, line, UI_SCHULTE_X + 84.0f, SCHULTE_HEAD_Y - 8.0f, ACCENT_SCHULTE, UI_ALIGN_LEFT);
    }
    const float right = GAME_WIDTH - UI_SCHULTE_X;
    if (grid->phase == APP_SCHULTE_RUN) {
        char secs[16];
        format_seconds(secs, sizeof(secs), app_schulte_elapsed_ms(grid, frame->now_ms));
        snprintf(line, sizeof(line), "%s 秒", secs);
        text(view, UI_FONT_S, line, right, SCHULTE_HEAD_Y, FG, UI_ALIGN_RIGHT);
    } else if (grid->phase == APP_SCHULTE_READY) {
        if (grid->best_ms) {
            char secs[16];
            format_seconds(secs, sizeof(secs), grid->best_ms);
            snprintf(line, sizeof(line), "最佳 %s 秒", secs);
        } else {
            snprintf(line, sizeof(line), "%s", "从 1 点到 25");
        }
        text(view, UI_FONT_S, line, right, SCHULTE_HEAD_Y, DIM, UI_ALIGN_RIGHT);
    }

    const float step = UI_SCHULTE_CELL + UI_SCHULTE_GAP;
    const float digit_top = (UI_SCHULTE_CELL - ui_text_line_px(UI_FONT_M)) / 2.0f;
    for (int cell = 0; cell < APP_SCHULTE_CELLS; ++cell) {
        const float left = UI_SCHULTE_X + (float)(cell % APP_SCHULTE_SIDE) * step;
        const float top = UI_SCHULTE_Y + (float)(cell / APP_SCHULTE_SIDE) * step;
        const uint8_t number = grid->cells[cell];
        const bool found = number < grid->next;
        const bool missed = cell == grid->miss_cell && frame->now_ms - grid->miss_ms < MISS_FLASH_MS;
        const Color fill = missed ? MISS : found ? SURFACE1 : SURFACE2;
        DrawRectangleRounded((Rectangle) {left, top, UI_SCHULTE_CELL, UI_SCHULTE_CELL}, 0.18f, 8, fill);
        snprintf(line, sizeof(line), "%u", (unsigned)number);
        text(view, UI_FONT_M, line, left + UI_SCHULTE_CELL / 2.0f, top + digit_top,
             found ? SURFACE3 : FG, UI_ALIGN_CENTER);
    }
    if (grid->phase == APP_SCHULTE_DONE) {
        draw_schulte_result(view, grid, frame->now_ms);
    }
}

/* ---- Timer ------------------------------------------------------------ */

static const char *timer_status(const app_timer_t *timer, bool fresh)
{
    if (timer->mode == APP_TIMER_COUNTDOWN && timer->ringing) {
        return "时间到！点一下停止";
    }
    if (fresh) {
        return "点一下开始";
    }
    if (app_timer_running(timer)) {
        return timer->mode == APP_TIMER_COUNTDOWN ? "倒计时中" : "计时中";
    }
    return "已暂停 · 点一下继续";
}

void ui_draw_timer(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_timer_t *timer = &frame->tools->timer;
    for (int i = 0; i < APP_TIMER_MODES; ++i) {
        ui_draw_chip(view, ui_chip_left(APP_TIMER_MODES, UI_TIMER_TAB_W, i), UI_CHIP_Y, UI_TIMER_TAB_W,
                     TIMER_TABS[i], timer->mode == (app_timer_mode_t)i, ACCENT_TIMER);
    }
    const bool countdown = timer->mode == APP_TIMER_COUNTDOWN;
    const bool fresh = app_timer_fresh(timer, frame->now_ms);
    const bool running = app_timer_running(timer);
    const bool ringing = countdown && timer->ringing;
    const int64_t shown = app_timer_shown_ms(timer, frame->now_ms);
    /* A countdown rounds up so it reaches 00:00 exactly when it rings. */
    const long seconds = (long)((countdown ? shown + MS_PER_S - 1 : shown) / MS_PER_S);
    char line[24];
    snprintf(line, sizeof(line), "%02ld:%02ld", seconds / S_PER_MIN, seconds % S_PER_MIN);
    Color digits = running || fresh ? FG : MUT;
    if (ringing) {
        digits = (frame->now_ms / RING_BLINK_MS) % 2 ? ACCENT_TIMER : FG;
    }
    text(view, UI_FONT_XL, line, GAME_WIDTH / 2.0f, UI_TIMER_TIME_Y, digits, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, timer_status(timer, fresh), GAME_WIDTH / 2.0f, 262.0f,
         running || ringing ? ACCENT_TIMER : MUT, UI_ALIGN_CENTER);

    if (countdown && fresh) {
        for (int i = 0; i < APP_TIMER_PRESETS; ++i) {
            snprintf(line, sizeof(line), "%u 分", (unsigned)app_timer_preset_min((uint8_t)i));
            ui_draw_chip(view, ui_chip_left(APP_TIMER_PRESETS, UI_TIMER_PRESET_W, i), UI_TIMER_PRESET_Y,
                         UI_TIMER_PRESET_W, line, timer->preset == i, ACCENT_TIMER);
        }
    } else if (!fresh && !running) {
        const Rectangle pill = {UI_TIMER_RESET_X, UI_TIMER_RESET_Y, UI_TIMER_RESET_W, UI_TIMER_RESET_H};
        DrawRectangleRounded(pill, CHIP_ROUNDNESS, 8, SURFACE2);
        text(view, UI_FONT_S, "重置", GAME_WIDTH / 2.0f, UI_TIMER_RESET_Y + 8.0f, MUT, UI_ALIGN_CENTER);
    }
}

/* ---- Grok ------------------------------------------------------------- */

/* Microphone, drawn in the orb while ready or listening. */
static const char *const GROK_MIC[GROK_ICON] = {
    "...###...", "..#####..", "..#####..", "..#####..", "#.#####.#",
    "#..###..#", ".#.....#.", "..#####..", "....#....",
};

static void grok_icon(const char *const *rows, Color color)
{
    const int left = UI_GROK_CX - GROK_ICON * GROK_ICON_PX / 2;
    const int top = UI_GROK_CY - GROK_ICON * GROK_ICON_PX / 2;
    for (int row = 0; row < GROK_ICON; ++row) {
        for (int col = 0; col < GROK_ICON; ++col) {
            if (rows[row][col] == '#') {
                DrawRectangle(left + col * GROK_ICON_PX, top + row * GROK_ICON_PX, GROK_ICON_PX,
                              GROK_ICON_PX, color);
            }
        }
    }
}

static void grok_ring(float radius, float thick, Color color)
{
    DrawPolyLinesEx((Vector2) {UI_GROK_CX, UI_GROK_CY}, GROK_RING_SIDES, radius, 0.0f, thick, color);
}

/* Rings that leave the orb and fade, one every @p period_ms. */
static void grok_ripples(float radius, int64_t now_ms, int period_ms, Color color)
{
    for (int i = 0; i < 2; ++i) {
        const float age = (float)((now_ms + i * period_ms / 2) % period_ms) / (float)period_ms;
        grok_ring(radius + 8.0f + age * 24.0f, 3.0f, ColorAlpha(color, 0.5f * (1.0f - age)));
    }
}

/* Equaliser bars that follow the voice level, staggered per bar. */
static void grok_bars(float level, int64_t now_ms, Color color)
{
    const int width = GROK_BARS * GROK_BAR_W + (GROK_BARS - 1) * GROK_BAR_GAP;
    for (int i = 0; i < GROK_BARS; ++i) {
        const float wobble = 0.55f + 0.45f * sinf((float)now_ms * 0.018f + (float)i * 1.7f);
        const float shape = 1.0f - fabsf((float)i - (GROK_BARS - 1) / 2.0f) * 0.18f;
        const float h = GROK_BAR_MIN + (GROK_BAR_MAX - GROK_BAR_MIN) * level * wobble * shape;
        const Rectangle bar = {UI_GROK_CX - width / 2.0f + (float)i * (GROK_BAR_W + GROK_BAR_GAP),
                               UI_GROK_CY - h / 2.0f, GROK_BAR_W, h};
        DrawRectangleRounded(bar, 1.0f, 6, color);
    }
}

static void grok_dots(int64_t now_ms, Color color)
{
    for (int i = 0; i < GROK_DOTS; ++i) {
        const float hop = fabsf(sinf((float)now_ms * 0.006f - (float)i * 0.9f));
        DrawCircle(UI_GROK_CX + (i - 1) * 28, UI_GROK_CY - (int)(hop * 14.0f), 8.0f, color);
    }
}

static const char *grok_error_text(ui_grok_error_t error)
{
    switch (error) {
    case UI_GROK_ERR_NO_KEY: return "Mac 上还没设置 xAI 密钥";
    case UI_GROK_ERR_QUOTA: return "今天的通话额度用完了";
    case UI_GROK_ERR_SHORT: return "按久一点再说";
    case UI_GROK_ERR_TIMEOUT: return "Grok 没有回应";
    case UI_GROK_ERR_SPEAKER: return "喇叭打不开";
    case UI_GROK_ERR_NOT_PAIRED: return "桥接已绑定别的设备";
    default: return "出错了，稍后再试";
    }
}

void ui_draw_grok(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const ui_grok_t *grok = &frame->tools->grok;
    const int64_t now = frame->now_ms;
    const float breathe = sinf((float)now * 0.003f);
    const char *status = "按住说话";
    const char *hint = "松开后 Grok 回答";
    text(view, UI_FONT_S, "Grok", GAME_WIDTH / 2.0f, GROK_TITLE_Y, MUT, UI_ALIGN_CENTER);
    switch (grok->phase) {
    case UI_GROK_NO_WIFI:
    case UI_GROK_SEARCHING:
        grok_ring(UI_GROK_ORB_R + 3.0f * breathe, 3.0f, DIM);
        grok_dots(now, DIM);
        status = grok->phase == UI_GROK_NO_WIFI ? "未连接 Wi-Fi" : "正在找 Mac 上的桥接";
        hint = grok->phase == UI_GROK_NO_WIFI ? "先在 Vibe Mode 里配好网络" : "在 Mac 上运行 grok_bridge.py";
        break;
    case UI_GROK_READY:
        DrawCircle(UI_GROK_CX, UI_GROK_CY, UI_GROK_ORB_R + 2.0f * breathe, SURFACE2);
        grok_ring(UI_GROK_ORB_R + 2.0f * breathe, 2.0f, ColorAlpha(ACCENT_GROK, 0.5f));
        grok_icon(GROK_MIC, MUT);
        break;
    case UI_GROK_LISTENING: {
        const float radius = UI_GROK_ORB_R + 6.0f + grok->level * 24.0f;
        grok_ripples(radius, now, 900, ACCENT_GROK);
        DrawCircle(UI_GROK_CX, UI_GROK_CY, radius, ACCENT_GROK);
        grok_icon(GROK_MIC, INK);
        status = "正在听…";
        hint = "说完松开";
        break;
    }
    case UI_GROK_THINKING:
        DrawCircle(UI_GROK_CX, UI_GROK_CY, UI_GROK_ORB_R, SURFACE2);
        grok_ring(UI_GROK_ORB_R, 2.0f, ColorAlpha(ACCENT_GROK, 0.35f + 0.25f * breathe));
        grok_dots(now, ACCENT_GROK);
        status = "Grok 在想…";
        hint = "按住可以重新说";
        break;
    case UI_GROK_SPEAKING: {
        const float radius = UI_GROK_ORB_R + grok->level * 16.0f;
        grok_ripples(radius, now, 1400, ACCENT_GROK);
        DrawCircle(UI_GROK_CX, UI_GROK_CY, radius, mix(ACCENT_GROK, 0.85f));
        grok_bars(0.25f + 0.75f * grok->level, now, INK);
        status = "Grok 在说";
        hint = "按住打断，接着说";
        break;
    }
    case UI_GROK_ERROR:
    default:
        DrawCircle(UI_GROK_CX, UI_GROK_CY, UI_GROK_ORB_R, SURFACE1);
        grok_ring(UI_GROK_ORB_R, 3.0f, MISS);
        grok_icon(GROK_MIC, DIM);
        status = grok_error_text(grok->error);
        hint = "按住再试一次";
        break;
    }
    text(view, UI_FONT_S, status, GAME_WIDTH / 2.0f, UI_GROK_STATUS_Y,
         grok->phase == UI_GROK_ERROR ? MISS : FG, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, hint, GAME_WIDTH / 2.0f, UI_GROK_HINT_Y, DIM, UI_ALIGN_CENTER);
}

/* ---- Pet-page chat pill -------------------------------------------------- */

/* Small live mark left of the pill text: voice dot, thinking dots or bars. */
static void chat_mark(const ui_grok_t *grok, float cx, float cy, int64_t now_ms, Color color)
{
    switch (grok->phase) {
    case UI_GROK_LISTENING: {
        const float pulse = (float)(now_ms % 900) / 900.0f;
        DrawCircleLines((int)cx, (int)cy, 7.0f + pulse * 6.0f, ColorAlpha(color, 1.0f - pulse));
        DrawCircle((int)cx, (int)cy, 5.0f + grok->level * 4.0f, color);
        break;
    }
    case UI_GROK_THINKING:
        for (int i = 0; i < GROK_DOTS; ++i) {
            const float hop = fabsf(sinf((float)now_ms * 0.006f - (float)i * 0.9f));
            DrawCircle((int)cx + (i - 1) * 9, (int)(cy - hop * 5.0f), 3.0f, color);
        }
        break;
    case UI_GROK_SPEAKING:
        for (int i = 0; i < 3; ++i) {
            const float wobble = 0.5f + 0.5f * sinf((float)now_ms * 0.018f + (float)i * 1.7f);
            const float h = 6.0f + 14.0f * (0.3f + 0.7f * grok->level) * wobble;
            DrawRectangleRounded((Rectangle) {cx - 10.0f + (float)i * 8.0f, cy - h / 2.0f, 4.0f, h},
                                 1.0f, 4, color);
        }
        break;
    default:
        DrawCircle((int)cx, (int)cy, 5.0f, color);
        break;
    }
}

void ui_draw_pet_chat(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_ui_scenes_t *tools = frame->tools;
    const ui_grok_t *grok = &tools->grok;
    const int64_t now = frame->now_ms;
    const char *status = NULL;
    const char *hint = NULL;
    Color mark = ACCENT_GROK;
    switch (grok->phase) {
    case UI_GROK_LISTENING:
        status = "正在听…";
        hint = "再按一下发送";
        break;
    case UI_GROK_THINKING:
        status = "Grok 在想…";
        break;
    case UI_GROK_SPEAKING:
        status = "Grok 在说";
        hint = "按一下打断";
        break;
    case UI_GROK_ERROR:
        status = grok->error == UI_GROK_ERR_SHORT ? "说完再按一下" : grok_error_text(grok->error);
        mark = MISS;
        break;
    case UI_GROK_NO_WIFI:
    case UI_GROK_SEARCHING:
        if (tools->grok_note_ms && now - tools->grok_note_ms < CHAT_NOTE_MS) {
            status = grok->phase == UI_GROK_NO_WIFI ? "未连接 Wi-Fi" : "正在找 Mac 上的桥接";
            mark = DIM;
        }
        break;
    default:
        break;
    }
    if (!status) {
        return;
    }
    const int status_w = ui_text_width(&view->text, UI_FONT_S, status);
    const int hint_w = hint ? CHAT_GAP + ui_text_width(&view->text, UI_FONT_S, hint) : 0;
    const float width = (float)(2 * CHAT_PILL_PAD + CHAT_MARK_W + CHAT_GAP + status_w + hint_w);
    const float left = (GAME_WIDTH - width) / 2.0f;
    const float cy = CHAT_PILL_TOP + CHAT_PILL_H / 2.0f;
    DrawRectangleRounded((Rectangle) {left, CHAT_PILL_TOP, width, CHAT_PILL_H}, 1.0f, 12,
                         ColorAlpha(SURFACE2, 0.92f));
    chat_mark(grok, left + CHAT_PILL_PAD + CHAT_MARK_W / 2.0f, cy, now, mark);
    const float x = left + CHAT_PILL_PAD + CHAT_MARK_W + CHAT_GAP;
    const float top = cy - ui_text_line_px(UI_FONT_S) / 2.0f;
    text(view, UI_FONT_S, status, x, top, grok->phase == UI_GROK_ERROR ? MISS : FG, UI_ALIGN_LEFT);
    if (hint) {
        text(view, UI_FONT_S, hint, x + (float)(status_w + CHAT_GAP), top, MUT, UI_ALIGN_LEFT);
    }
}

/* ---- Lock screen ------------------------------------------------------ */

/* Light 7 px dot with its corners cut, top-left at (left, top). Three spans
 * are far cheaper than DrawCircle's 36 triangles, and there are ~300 dots. */
static void qr_dot(int left, int top, Color color)
{
    DrawRectangle(left, top + 2, 7, 3, color);
    DrawRectangle(left + 1, top + 1, 5, 5, color);
    DrawRectangle(left + 2, top, 3, 7, color);
}

/* Round finder: ring and centre disc over a 7-module square. */
static void qr_finder(int left, int top, Color color)
{
    const int module = UI_LOCK_QR_MODULE;
    const int cx = left + LOCK_QR_FINDER * module / 2;
    const int cy = top + LOCK_QR_FINDER * module / 2;
    DrawCircle(cx, cy, 3.5f * module - 0.5f, color);
    DrawCircle(cx, cy, 2.6f * module, BLACK);
    DrawCircle(cx, cy, 1.45f * module, color);
}

static bool in_finder(int row, int col)
{
    const int far = LOCK_QR_MODULES - LOCK_QR_FINDER;
    return (row < LOCK_QR_FINDER && (col < LOCK_QR_FINDER || col >= far)) ||
           (row >= far && col < LOCK_QR_FINDER);
}

void ui_draw_lock(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const int top = -(int)frame->shell.lock_px;
    DrawRectangle(0, top, GAME_WIDTH, GAME_HEIGHT, BLACK);
    const Rectangle src = view->avatar.source;
    const Rectangle dest = {UI_LOCK_AVATAR_X, (float)(top + UI_LOCK_AVATAR_Y), src.width, src.height};
    DrawTexturePro(view->lock.texture, src, dest, (Vector2) {0.0f, 0.0f}, 0.0f, WHITE);
    const int module = UI_LOCK_QR_MODULE;
    const int qr_top = top + UI_LOCK_QR_Y;
    for (int row = 0; row < LOCK_QR_MODULES; ++row) {
        for (int col = 0; col < LOCK_QR_MODULES; ++col) {
            if (!in_finder(row, col) && (LOCK_QR_ROWS[row] >> (LOCK_QR_MODULES - 1 - col) & 1U)) {
                qr_dot(UI_LOCK_QR_X + col * module, qr_top + row * module, WHITE);
            }
        }
    }
    const int far = (LOCK_QR_MODULES - LOCK_QR_FINDER) * module;
    qr_finder(UI_LOCK_QR_X, qr_top, WHITE);
    qr_finder(UI_LOCK_QR_X + far, qr_top, WHITE);
    qr_finder(UI_LOCK_QR_X, qr_top + far, WHITE);
    /* Home bar rides with the layer; it lights up while the swipe is held. */
    const Rectangle bar = {(GAME_WIDTH - UI_HOME_BAR_W) / 2.0f, (float)(top + UI_HOME_BAR_Y),
                           UI_HOME_BAR_W, UI_HOME_BAR_H};
    DrawRectangleRounded(bar, 1.0f, 6, frame->shell.lock_px > 0.0f ? FG : MUT);
}
