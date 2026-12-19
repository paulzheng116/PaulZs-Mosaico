// SPDX-License-Identifier: Apache-2.0
/* Whack-a-mole, 2048 and the tilt maze, in the launcher's pixel style: sprites
 * are drawn as runs of square cells, never scaled bitmaps. */
#include "private/app_ui_view_apps.h"

#include <math.h>
#include <stdio.h>
#include "private/app_ui_layout.h"
#include "private/game_config.h"

enum {
    MS_PER_S = 1000,
    HEAD_Y = 18,
    /* Mole: 16 x 14 sprite of 6 px cells; its top sits 70 px above the rim when up. */
    MOLE_PX = 6, MOLE_COLS = 16, MOLE_ROWS = 14, MOLE_RISE_PX = 70,
    HOLE_HALF_W = 60, HOLE_HALF_H = 14, HOLE_CELL = 4,
    MOLE_BAR_Y = 62, MOLE_BAR_H = 8, MOLE_HURRY_MS = 10000,
    SCORE_FLASH_MS = 220, FLOAT_MS = 520, FLOAT_RISE_PX = 44,
    COMBO_SHOW_MIN = 3, MOLE_READY_Y = 100,
    /* 2048. */
    SLIDE_MS = 90, BUMP_MS = 160, POP_MS = 140, WIN_TOAST_MS = 2500,
    /* Maze. */
    MAZE_HINT_MS = 5000, MAZE_SINK_MS = 420,
};
#define TILE_ROUNDNESS 0.14f

static const Color FG = UI_COLOR_FG;
static const Color MUT = UI_COLOR_MUT;
static const Color DIM = UI_COLOR_DIM;
static const Color SURFACE1 = UI_COLOR_SURFACE1;
static const Color SURFACE2 = UI_COLOR_SURFACE2;
static const Color SURFACE3 = UI_COLOR_SURFACE3;
static const Color INK = UI_COLOR_INK;
static const Color MISS = UI_COLOR_MISS;
static const Color ACCENT_MOLE = UI_ACCENT_MOLE;
static const Color ACCENT_2048 = UI_ACCENT_2048;
static const Color ACCENT_MAZE = UI_ACCENT_MAZE;
static const Color STAR_GOLD = {250, 204, 21, 255};

static Color mix(Color color, float share)
{
    return (Color) {(uint8_t)(color.r * share), (uint8_t)(color.g * share), (uint8_t)(color.b * share), 255};
}

static Color fade(Color color, float alpha)
{
    color.a = (uint8_t)(255.0f * (alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha));
    return color;
}

static void text(const app_ui_view_t *view, ui_font_t font, const char *utf8, float x, float top,
                 Color color, ui_align_t align)
{
    ui_text_draw(&view->text, font, utf8, x, top, color, align);
}

static void format_tenths(char *out, size_t size, uint32_t ms)
{
    snprintf(out, size, "%lu.%lu", (unsigned long)(ms / MS_PER_S), (unsigned long)(ms % MS_PER_S / 100U));
}

/* Rounded card with up to three centred lines (label, big value, note). */
static void result_card(const app_ui_view_t *view, float top, const char *label, const char *value,
                        const char *note, Color note_color, const char *hint)
{
    const Rectangle card = {64.0f, top, 352.0f, 220.0f};
    DrawRectangleRounded(card, 0.12f, 10, SURFACE2);
    const float cx = GAME_WIDTH / 2.0f;
    text(view, UI_FONT_S, label, cx, top + 22.0f, MUT, UI_ALIGN_CENTER);
    text(view, UI_FONT_L, value, cx, top + 58.0f, FG, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, note, cx, top + 140.0f, note_color, UI_ALIGN_CENTER);
    text(view, UI_FONT_S, hint, cx, top + 178.0f, DIM, UI_ALIGN_CENTER);
}

/* ---- Whack-a-mole ----------------------------------------------------- */

/* B body, F face, E eye, N nose, W teeth, C claws. */
static const char *const MOLE_SPRITE[MOLE_ROWS] = {
    ".....BBBBBB.....",
    "...BBBBBBBBBB...",
    "..BBBBBBBBBBBB..",
    ".BBBEBBBBBBEBBB.",
    ".BBBEBBBBBBEBBB.",
    ".BBBBBFFFFBBBBB.",
    "BBBBBFFNNFFBBBBB",
    "BBBBBFFNNFFBBBBB",
    "BBBBBBFWWFBBBBBB",
    "BBBBBBBWWBBBBBBB",
    "BCCBBBBBBBBBBCCB",
    "BCCBBBBBBBBBBCCB",
    "BBBBBBBBBBBBBBBB",
    "BBBBBBBBBBBBBBBB",
};

typedef struct {
    Color body, face;
} mole_palette_t;

static const mole_palette_t MOLE_BROWN = {{139, 94, 60, 255}, {214, 170, 128, 255}};
static const mole_palette_t MOLE_GOLDEN = {{234, 179, 8, 255}, {254, 240, 138, 255}};
static const Color NOSE = {255, 128, 160, 255};
static const Color DIRT = {92, 64, 40, 255};
static const Color DIRT_LIGHT = {128, 92, 60, 255};
static const Color HOLE = {24, 16, 10, 255};

static Color sprite_color(char cell, const mole_palette_t *palette, bool dizzy)
{
    switch (cell) {
    case 'B': return palette->body;
    case 'F': return palette->face;
    case 'E': return dizzy ? palette->body : INK;
    case 'N': return NOSE;
    case 'W': return FG;
    case 'C': return palette->face;
    default: return BLANK;
    }
}

static void draw_mole_sprite(int left, int top, bool gold, bool dizzy)
{
    const mole_palette_t *palette = gold ? &MOLE_GOLDEN : &MOLE_BROWN;
    for (int row = 0; row < MOLE_ROWS; ++row) {
        int col = 0;
        while (col < MOLE_COLS) {
            const char cell = MOLE_SPRITE[row][col];
            int end = col;
            while (end + 1 < MOLE_COLS && MOLE_SPRITE[row][end + 1] == cell) {
                ++end;
            }
            if (cell != '.') {
                DrawRectangle(left + col * MOLE_PX, top + row * MOLE_PX, (end - col + 1) * MOLE_PX, MOLE_PX,
                              sprite_color(cell, palette, dizzy));
            }
            col = end + 1;
        }
    }
    if (dizzy) {
        /* X eyes over cells 3..5 and 10..12, rows 2..4. */
        static const int8_t X_CELLS[5][2] = {{0, 0}, {2, 0}, {1, 1}, {0, 2}, {2, 2}};
        for (int eye = 0; eye < 2; ++eye) {
            for (int i = 0; i < 5; ++i) {
                DrawRectangle(left + (3 + eye * 7 + X_CELLS[i][0]) * MOLE_PX,
                              top + (2 + X_CELLS[i][1]) * MOLE_PX, MOLE_PX, MOLE_PX, INK);
            }
        }
    }
}

/* Pixel ellipse filled with @p color, rows of HOLE_CELL px. @p lower_only keeps the front half. */
static void pixel_ellipse(int cx, int cy, int half_w, int half_h, Color color, bool lower_only)
{
    for (int y = lower_only ? 0 : -half_h; y < half_h; y += HOLE_CELL) {
        const float v = ((float)y + HOLE_CELL / 2.0f) / (float)half_h;
        const int w = (int)((float)half_w * sqrtf(fmaxf(0.0f, 1.0f - v * v)) / HOLE_CELL) * HOLE_CELL;
        if (w > 0) {
            DrawRectangle(cx - w, cy + y, 2 * w, HOLE_CELL, color);
        }
    }
}

static void draw_stars(int cx, int top, int64_t age_ms)
{
    for (int i = 0; i < 3; ++i) {
        const float angle = (float)age_ms * 0.012f + (float)i * 2.094f;
        const int x = cx + (int)(28.0f * cosf(angle));
        const int y = top - 8 + (int)(8.0f * sinf(angle));
        DrawRectangle(x - 2, y - 6, 4, 12, STAR_GOLD);
        DrawRectangle(x - 6, y - 2, 12, 4, STAR_GOLD);
    }
}

static void draw_hole(const app_ui_view_t *view, const app_mole_t *mole, int hole, int64_t now_ms)
{
    const int cx = UI_MOLE_X0 + (hole % APP_MOLE_SIDE) * UI_MOLE_DX;
    const int rim = UI_MOLE_RIM0 + (hole / APP_MOLE_SIDE) * UI_MOLE_DY;
    pixel_ellipse(cx, rim, HOLE_HALF_W + 8, HOLE_HALF_H + 6, DIRT, false);
    pixel_ellipse(cx, rim, HOLE_HALF_W, HOLE_HALF_H, HOLE, false);
    const app_mole_hole_t *h = &mole->holes[hole];
    const bool ready_mole = mole->phase == APP_MOLE_READY && hole == APP_MOLE_HOLES / 2;
    const float height = ready_mole ? 1.0f : app_mole_height(mole, hole, now_ms);
    if (height > 0.0f) {
        const int width = MOLE_COLS * MOLE_PX;
        const int top = rim - MOLE_RISE_PX + (int)((1.0f - height) * MOLE_ROWS * MOLE_PX);
        /* Clip at the rim: the lower body stays inside the hole. */
        BeginScissorMode(cx - width / 2, rim - MOLE_RISE_PX - 40, width, MOLE_RISE_PX + 40);
        const bool dizzy = h->state == APP_MOLE_HIT;
        draw_mole_sprite(cx - width / 2, top, h->gold && !ready_mole, dizzy);
        EndScissorMode();
        if (dizzy) {
            draw_stars(cx, top, now_ms - h->since_ms);
        }
    }
    pixel_ellipse(cx, rim, HOLE_HALF_W + 8, HOLE_HALF_H + 6, DIRT_LIGHT, true);
    pixel_ellipse(cx, rim + 2, HOLE_HALF_W - 4, HOLE_HALF_H - 2, DIRT, true);
    if (h->state == APP_MOLE_HIT) {
        const int64_t age = now_ms - h->since_ms;
        if (age < FLOAT_MS) {
            const float t = (float)age / FLOAT_MS;
            text(view, UI_FONT_S, h->gold ? "+3" : "+1", (float)cx,
                 (float)(rim - MOLE_RISE_PX - 30) - FLOAT_RISE_PX * t, fade(h->gold ? STAR_GOLD : FG, 1.0f - t),
                 UI_ALIGN_CENTER);
        }
    }
}

void ui_draw_mole(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_mole_t *mole = &frame->tools->mole;
    const int64_t now = frame->now_ms;
    char line[64];
    const bool flash = mole->hit_ms && now - mole->hit_ms < SCORE_FLASH_MS;
    snprintf(line, sizeof(line), "得分 %u", (unsigned)mole->score);
    text(view, UI_FONT_S, line, 40.0f, HEAD_Y, flash ? ACCENT_MOLE : FG, UI_ALIGN_LEFT);
    const uint32_t left = app_mole_left_ms(mole, now);
    const bool hurry = mole->phase == APP_MOLE_RUN && left < MOLE_HURRY_MS;
    snprintf(line, sizeof(line), "%lu 秒", (unsigned long)((left + MS_PER_S - 1) / MS_PER_S));
    text(view, UI_FONT_S, line, GAME_WIDTH - 40.0f, HEAD_Y, hurry ? MISS : FG, UI_ALIGN_RIGHT);
    if (mole->phase == APP_MOLE_RUN && mole->combo >= COMBO_SHOW_MIN) {
        snprintf(line, sizeof(line), "连击 x%u", (unsigned)mole->combo);
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, HEAD_Y, ACCENT_MOLE, UI_ALIGN_CENTER);
    }
    const Rectangle bar = {40.0f, MOLE_BAR_Y, GAME_WIDTH - 80.0f, MOLE_BAR_H};
    DrawRectangleRounded(bar, 1.0f, 6, SURFACE2);
    const float share = (float)left / APP_MOLE_ROUND_MS;
    if (share > 0.0f) {
        DrawRectangleRounded((Rectangle) {bar.x, bar.y, bar.width * share, bar.height}, 1.0f, 6,
                             hurry ? MISS : ACCENT_MOLE);
    }
    for (int hole = 0; hole < APP_MOLE_HOLES; ++hole) {
        draw_hole(view, mole, hole, now);
    }
    if (mole->phase == APP_MOLE_READY) {
        if (mole->best) {
            snprintf(line, sizeof(line), "点一下开始 · 最佳 %u", (unsigned)mole->best);
        } else {
            snprintf(line, sizeof(line), "%s", "点一下开始");
        }
        const float y = MOLE_READY_Y;   /* Between the bar and the (empty) top row. */
        const Rectangle pill = {100.0f, y - 6.0f, 280.0f, 40.0f};
        DrawRectangleRounded(pill, 0.5f, 8, SURFACE2);
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, y, FG, UI_ALIGN_CENTER);
    } else if (mole->phase == APP_MOLE_DONE) {
        char value[16];
        char note[48];
        snprintf(value, sizeof(value), "%u", (unsigned)mole->score);
        if (mole->new_best) {
            snprintf(note, sizeof(note), "新纪录！最高连击 %u", (unsigned)mole->max_combo);
        } else {
            snprintf(note, sizeof(note), "最佳 %u · 最高连击 %u", (unsigned)mole->best, (unsigned)mole->max_combo);
        }
        result_card(view, 132.0f, "本局得分", value, note, mole->new_best ? ACCENT_MOLE : MUT, "点一下再来一局");
    }
}

/* ---- 2048 ------------------------------------------------------------- */

static Color tile_color(uint8_t exp)
{
    static const Color COLORS[] = {
        {0, 0, 0, 255},       /* unused */
        {72, 74, 84, 255},    /* 2 */
        {98, 94, 120, 255},   /* 4 */
        UI_ACCENT_DICE,       /* 8 */
        UI_ACCENT_POMO,       /* 16 */
        UI_ACCENT_DRUM,       /* 32 */
        UI_ACCENT_FISH,       /* 64 */
        UI_ACCENT_SCHULTE,    /* 128 */
        UI_ACCENT_CLOCK,      /* 256 */
        UI_ACCENT_BREAK,      /* 512 */
        UI_ACCENT_EAT,        /* 1024 */
        {250, 204, 21, 255},  /* 2048 */
    };
    const int count = (int)(sizeof(COLORS) / sizeof(COLORS[0]));
    return exp < count ? COLORS[exp] : FG;
}

static bool dark_tile(uint8_t exp)
{
    return exp <= 2 || exp == 6 || exp == 7;   /* Grey, purple and blue tiles take light text. */
}

static void cell_origin(int cell, float *x, float *y)
{
    const float step = UI_2048_CELL + UI_2048_GAP;
    *x = UI_2048_X + UI_2048_GAP + (float)(cell % APP_2048_SIDE) * step;
    *y = UI_2048_Y + UI_2048_GAP + (float)(cell / APP_2048_SIDE) * step;
}

static void draw_tile(const app_ui_view_t *view, float x, float y, uint8_t exp, float scale)
{
    const float size = UI_2048_CELL * scale;
    const float inset = (UI_2048_CELL - size) / 2.0f;
    DrawRectangleRounded((Rectangle) {x + inset, y + inset, size, size}, TILE_ROUNDNESS, 8, tile_color(exp));
    if (scale < 0.6f) {
        return;   /* Too small for its number while popping in. */
    }
    char value[16];
    snprintf(value, sizeof(value), "%lu", 1UL << exp);
    const ui_font_t font = exp >= 10 ? UI_FONT_S : UI_FONT_M;
    const float top = y + (UI_2048_CELL - ui_text_line_px(font)) / 2.0f;
    text(view, font, value, x + UI_2048_CELL / 2.0f, top, dark_tile(exp) ? FG : INK, UI_ALIGN_CENTER);
}

static float bump_scale(int64_t since_ms)
{
    if (since_ms < 0 || since_ms >= BUMP_MS) {
        return 1.0f;
    }
    return 1.0f + 0.12f * sinf((float)since_ms / BUMP_MS * 3.14159265f);
}

static void draw_board_tiles(const app_ui_view_t *view, const app_2048_t *game, int64_t now_ms)
{
    const int64_t since = now_ms - game->move_ms;
    if (since >= 0 && since < SLIDE_MS && game->slide_count) {
        const float t = (float)since / SLIDE_MS;
        for (int i = 0; i < game->slide_count; ++i) {
            float fx = 0.0f, fy = 0.0f, tx = 0.0f, ty = 0.0f;
            cell_origin(game->slides[i].from, &fx, &fy);
            cell_origin(game->slides[i].to, &tx, &ty);
            draw_tile(view, fx + (tx - fx) * t, fy + (ty - fy) * t, game->slides[i].exp, 1.0f);
        }
        return;
    }
    const int64_t settled = game->slide_count ? since - SLIDE_MS : since;
    for (int cell = 0; cell < APP_2048_CELLS; ++cell) {
        if (!game->cell[cell]) {
            continue;
        }
        float x = 0.0f, y = 0.0f;
        cell_origin(cell, &x, &y);
        float scale = 1.0f;
        if (cell == game->spawned && settled < POP_MS) {
            scale = 0.3f + 0.7f * (float)settled / POP_MS;
        } else if (game->merged & (1U << cell)) {
            scale = bump_scale(settled);
        }
        draw_tile(view, x, y, game->cell[cell], scale);
    }
}

void ui_draw_2048(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_2048_t *game = &frame->tools->g2048;
    char line[40];
    snprintf(line, sizeof(line), "分数 %lu", (unsigned long)game->score);
    text(view, UI_FONT_S, line, UI_2048_X, HEAD_Y, FG, UI_ALIGN_LEFT);
    snprintf(line, sizeof(line), "最佳 %lu", (unsigned long)game->best);
    text(view, UI_FONT_S, line, UI_2048_X + 168.0f, HEAD_Y, DIM, UI_ALIGN_LEFT);
    const Rectangle pill = {UI_2048_NEW_X, UI_2048_NEW_Y, UI_2048_NEW_W, UI_2048_NEW_H};
    DrawRectangleRounded(pill, 0.5f, 8, SURFACE2);
    text(view, UI_FONT_S, "重来", pill.x + pill.width / 2.0f, pill.y + 8.0f, MUT, UI_ALIGN_CENTER);

    const float side = APP_2048_SIDE * UI_2048_CELL + (APP_2048_SIDE + 1) * UI_2048_GAP;
    DrawRectangleRounded((Rectangle) {UI_2048_X, UI_2048_Y, side, side}, 0.05f, 10, SURFACE1);
    for (int cell = 0; cell < APP_2048_CELLS; ++cell) {
        float x = 0.0f, y = 0.0f;
        cell_origin(cell, &x, &y);
        DrawRectangleRounded((Rectangle) {x, y, UI_2048_CELL, UI_2048_CELL}, TILE_ROUNDNESS, 8, SURFACE2);
    }
    draw_board_tiles(view, game, frame->now_ms);

    if (game->over) {
        DrawRectangle(UI_2048_X, UI_2048_Y, (int)side, (int)side, fade(BLACK, 0.55f));
        char value[16];
        char note[48];
        snprintf(value, sizeof(value), "%lu", (unsigned long)game->score);
        snprintf(note, sizeof(note), "最佳 %lu", (unsigned long)game->best);
        result_card(view, 138.0f, "游戏结束", value, note, MUT, "点一下再来一局");
    } else if (game->won && frame->now_ms - game->move_ms < WIN_TOAST_MS && game->slide_count) {
        bool fresh = false;   /* Only right after the move that made 2048. */
        for (int cell = 0; cell < APP_2048_CELLS; ++cell) {
            fresh = fresh || ((game->merged & (1U << cell)) && game->cell[cell] == APP_2048_WIN_EXP);
        }
        if (fresh) {
            const Rectangle toast = {150.0f, 220.0f, 180.0f, 56.0f};
            DrawRectangleRounded(toast, 0.5f, 8, ACCENT_2048);
            text(view, UI_FONT_M, "2048", toast.x + toast.width / 2.0f, toast.y + 8.0f, INK, UI_ALIGN_CENTER);
        }
    }
}

/* ---- Tilt maze -------------------------------------------------------- */

/* White pixel ball @p size px wide with its corners cut. */
static void pixel_ball(int left, int top, int size, Color color)
{
    const int cut = size / 4 > 1 ? size / 4 : 1;
    DrawRectangle(left + cut, top, size - 2 * cut, size, color);
    DrawRectangle(left, top + cut, size, size - 2 * cut, color);
}

void ui_draw_maze(const app_ui_view_t *view, const app_ui_frame_t *frame)
{
    const app_maze_t *maze = &frame->tools->maze;
    const int64_t now = frame->now_ms;
    const int block = UI_MAZE_SPAN / maze->grid;
    const int size = block * maze->grid;
    const int left = (GAME_WIDTH - size) / 2;
    const int top = UI_MAZE_TOP;
    char line[64];
    snprintf(line, sizeof(line), "第 %u 关", (unsigned)maze->level);
    text(view, UI_FONT_S, line, (float)left, HEAD_Y, FG, UI_ALIGN_LEFT);
    char secs[16];
    format_tenths(secs, sizeof(secs), app_maze_elapsed_ms(maze, now));
    snprintf(line, sizeof(line), "%s 秒", secs);
    text(view, UI_FONT_S, line, (float)(left + size), HEAD_Y, MUT, UI_ALIGN_RIGHT);
    if (maze->level == 1 && !maze->won && app_maze_elapsed_ms(maze, now) < MAZE_HINT_MS) {
        text(view, UI_FONT_S, "倾斜让球滚进洞", GAME_WIDTH / 2.0f, HEAD_Y, DIM, UI_ALIGN_CENTER);
    }

    /* Walls as horizontal runs, with a lit top edge for a little depth. */
    const Color wall = mix(ACCENT_MAZE, 0.42f);
    const int lip = block / 6 > 2 ? block / 6 : 2;
    for (int row = 0; row < maze->grid; ++row) {
        int col = 0;
        while (col < maze->grid) {
            if (!maze->wall[row][col]) {
                ++col;
                continue;
            }
            int end = col;
            while (end + 1 < maze->grid && maze->wall[row][end + 1]) {
                ++end;
            }
            const int x = left + col * block;
            const int y = top + row * block;
            const int w = (end - col + 1) * block;
            DrawRectangle(x, y, w, block, wall);
            if (row == 0 || !maze->wall[row - 1][col] || !maze->wall[row - 1][end]) {
                DrawRectangle(x, y, w, lip, ACCENT_MAZE);
            }
            col = end + 1;
        }
    }

    /* The hole pulses until the ball drops in. */
    const float goal = (float)maze->grid - 1.5f;
    const int gx = left + (int)(goal * block);
    const int gy = top + (int)(goal * block);
    const float pulse = maze->won ? 1.0f : 0.5f + 0.5f * sinf((float)now * 0.006f);
    DrawCircle(gx, gy, block * (0.40f + 0.06f * pulse), fade(ACCENT_MAZE, 0.5f + 0.5f * pulse));
    DrawCircle(gx, gy, block * 0.30f, INK);

    float ball = 2.0f * APP_MAZE_BALL_HALF * (float)block;
    if (maze->won) {
        const float t = (float)(now - maze->won_ms) / MAZE_SINK_MS;
        ball *= t >= 1.0f ? 0.0f : 1.0f - t;
    }
    if (ball >= 2.0f) {
        const int bs = (int)ball;
        const int bx = left + (int)(maze->x * block) - bs / 2;
        const int by = top + (int)(maze->y * block) - bs / 2;
        pixel_ball(bx + 2, by + 3, bs, SURFACE3);
        pixel_ball(bx, by, bs, FG);
    }
    if (maze->won) {
        format_tenths(secs, sizeof(secs), app_maze_elapsed_ms(maze, now));
        snprintf(line, sizeof(line), "过关！用时 %s 秒", secs);
        const Rectangle toast = {90.0f, 214.0f, 300.0f, 52.0f};
        DrawRectangleRounded(toast, 0.5f, 8, SURFACE2);
        text(view, UI_FONT_S, line, GAME_WIDTH / 2.0f, toast.y + 13.0f, ACCENT_MAZE, UI_ALIGN_CENTER);
    }
}
