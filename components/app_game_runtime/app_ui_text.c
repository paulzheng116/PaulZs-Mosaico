// SPDX-License-Identifier: Apache-2.0
#include "private/app_ui_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "private/ui_glyphs.h"

static uint32_t fnv1a(const char *text)
{
    uint32_t hash = 2166136261U;
    for (; *text; ++text) {
        hash = (hash ^ (uint8_t)*text) * 16777619U;
    }
    return hash;
}

void ui_text_close(ui_text_t *text)
{
    if (!text) {
        return;
    }
    for (int font = 0; font < UI_FONT_COUNT; ++font) {
        free(text->frames[font]);
        if (text->atlas[font].texture.id) {
            raylib_lite_atlas_unload(text->atlas[font]);
        }
    }
    memset(text, 0, sizeof(*text));
}

int ui_text_init(ui_text_t *text)
{
    if (!text) {
        return -1;
    }
    memset(text, 0, sizeof(*text));
    char name[16];
    for (int font = 0; font < UI_FONT_COUNT; ++font) {
        const ui_font_info_t *info = &UI_FONTS[font];
        text->atlas[font] = raylib_lite_atlas_load(info->atlas);
        text->frames[font] = calloc(info->count, sizeof(raylib_lite_sprite_frame_t));
        if (!text->atlas[font].texture.id || !text->frames[font]) {
            ui_text_close(text);
            return -1;
        }
        for (uint16_t i = 0; i < info->count; ++i) {
            snprintf(name, sizeof(name), "%c_%04lx", info->prefix, (unsigned long)info->glyphs[i].cp);
            if (raylib_lite_atlas_get_frame_copy(text->atlas[font], fnv1a(name),
                                                 &text->frames[font][i]) != RAYLIB_LITE_OK) {
                ui_text_close(text);
                return -1;
            }
        }
    }
    return 0;
}

int ui_text_line_px(ui_font_t font)
{
    return (unsigned)font < UI_FONT_COUNT ? UI_FONTS[font].line_px : 0;
}

/* Decode one UTF-8 scalar; malformed bytes advance by one and yield U+FFFD. */
static uint32_t next_codepoint(const char **cursor)
{
    const uint8_t *s = (const uint8_t *)*cursor;
    uint32_t cp = 0xFFFDU;
    int length = 1;
    if (s[0] < 0x80U) {
        cp = s[0];
    } else if ((s[0] & 0xE0U) == 0xC0U && (s[1] & 0xC0U) == 0x80U) {
        cp = ((s[0] & 0x1FU) << 6) | (s[1] & 0x3FU);
        length = 2;
    } else if ((s[0] & 0xF0U) == 0xE0U && (s[1] & 0xC0U) == 0x80U && (s[2] & 0xC0U) == 0x80U) {
        cp = ((s[0] & 0x0FU) << 12) | ((s[1] & 0x3FU) << 6) | (s[2] & 0x3FU);
        length = 3;
    } else if ((s[0] & 0xF8U) == 0xF0U && (s[1] & 0xC0U) == 0x80U &&
               (s[2] & 0xC0U) == 0x80U && (s[3] & 0xC0U) == 0x80U) {
        cp = ((s[0] & 0x07U) << 18) | ((s[1] & 0x3FU) << 12) | ((s[2] & 0x3FU) << 6) | (s[3] & 0x3FU);
        length = 4;
    }
    *cursor += length;
    return cp;
}

static int find_glyph(const ui_font_info_t *info, uint32_t cp)
{
    int low = 0;
    int high = (int)info->count - 1;
    while (low <= high) {
        const int mid = (low + high) / 2;
        if (info->glyphs[mid].cp == cp) {
            return mid;
        }
        if (info->glyphs[mid].cp < cp) {
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return -1;
}

int ui_text_width(const ui_text_t *text, ui_font_t font, const char *utf8)
{
    if (!text || (unsigned)font >= UI_FONT_COUNT || !utf8) {
        return 0;
    }
    const ui_font_info_t *info = &UI_FONTS[font];
    int width = 0;
    while (*utf8) {
        const int index = find_glyph(info, next_codepoint(&utf8));
        width += index >= 0 ? info->glyphs[index].adv : info->line_px / 2;
    }
    return width;
}

void ui_text_draw(const ui_text_t *text, ui_font_t font, const char *utf8,
                  float x, float top, Color color, ui_align_t align)
{
    if (!text || (unsigned)font >= UI_FONT_COUNT || !utf8 || !text->frames[font]) {
        return;
    }
    const ui_font_info_t *info = &UI_FONTS[font];
    float pen = x;
    if (align != UI_ALIGN_LEFT) {
        const int width = ui_text_width(text, font, utf8);
        pen -= align == UI_ALIGN_CENTER ? width / 2.0f : (float)width;
    }
    pen = (float)(int)(pen + 0.5f);   /* Whole pixels keep 1:1 blits crisp. */
    const float y = (float)(int)(top + 0.5f) - info->y_off;
    while (*utf8) {
        const int index = find_glyph(info, next_codepoint(&utf8));
        if (index < 0) {
            pen += info->line_px / 2;
            continue;
        }
        const ui_glyph_t *glyph = &info->glyphs[index];
        const raylib_lite_sprite_frame_t *frame = &text->frames[font][index];
        Rectangle source = frame->source;
        float left = pen - glyph->ox;
        if (info->opaque) {
            /* An opaque cell's black margin would cover its neighbour. */
            source.x += glyph->ox;
            source.width = glyph->adv;
            left = pen;
        }
        const Rectangle dest = {left, y, source.width, source.height};
        DrawTexturePro(text->atlas[font].texture, source, dest, (Vector2) {0.0f, 0.0f}, 0.0f, color);
        pen += glyph->adv;
    }
}
