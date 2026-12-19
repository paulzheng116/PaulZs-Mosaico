// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Pre-rendered glyph atlases (Noto Sans CJK SC Medium, see
 * assets_src/make_ui_glyphs.py) and a UTF-8 text drawer. Owned by the view. */
#include "raylib_lite_raylib.h"
#include "raylib_lite_2d.h"

typedef enum {
    UI_FONT_S = 0,   /* 24 px labels. */
    UI_FONT_M,       /* 40 px titles and dish names. */
    UI_FONT_L,       /* 64 px digits for timers and counters. */
    UI_FONT_XL,      /* 136 px clock digits. */
    UI_FONT_COUNT,
} ui_font_t;

typedef enum { UI_ALIGN_LEFT = 0, UI_ALIGN_CENTER, UI_ALIGN_RIGHT } ui_align_t;

typedef struct {
    raylib_lite_atlas_t atlas[UI_FONT_COUNT];
    raylib_lite_sprite_frame_t *frames[UI_FONT_COUNT];   /* Heap copies per glyph. */
} ui_text_t;

/** Load every glyph atlas; 0 on success, -1 on a missing asset or no memory. */
int ui_text_init(ui_text_t *text);
void ui_text_close(ui_text_t *text);
/** Line box height of @p font in pixels. */
int ui_text_line_px(ui_font_t font);
int ui_text_width(const ui_text_t *text, ui_font_t font, const char *utf8);
/** Draw @p utf8 with its line box top at @p top; x is the left/centre/right edge. */
void ui_text_draw(const ui_text_t *text, ui_font_t font, const char *utf8,
                  float x, float top, Color color, ui_align_t align);
