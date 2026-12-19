// SPDX-License-Identifier: Apache-2.0
#pragma once
/* Touch targets shared by the scene controller (hit tests) and the renderer.
 * Interactive targets stay above y = 436: touches that start in the bottom
 * 44 px belong to the go-Home swipe. */

enum {
    UI_SCREEN_PX = 480,
    /* Pomodoro dial and buttons. */
    UI_POMO_CX = 240, UI_POMO_CY = 214, UI_POMO_DIAL_R = 150, UI_POMO_DOTS = 60,
    UI_POMO_BTN_R = 26, UI_POMO_MINUS_X = 46, UI_POMO_PLUS_X = 434,
    UI_POMO_GIVEUP_X = 180, UI_POMO_GIVEUP_Y = 390, UI_POMO_GIVEUP_W = 120, UI_POMO_GIVEUP_H = 40,
    /* Chip rows (eat meals, dice count, timer tabs and presets). */
    UI_CHIP_Y = 28, UI_CHIP_H = 44, UI_CHIP_GAP = 12,
    UI_EAT_CHIP_W = 92, UI_DICE_CHIP_W = 80, UI_TIMER_TAB_W = 104, UI_TIMER_PRESET_W = 84,
    /* Eat: slot-machine reel window, five rows with the payline in the middle. */
    UI_EAT_REEL_X = 52, UI_EAT_REEL_Y = 94, UI_EAT_REEL_W = 336, UI_EAT_REEL_H = 290,
    UI_EAT_ROW_H = 58, UI_EAT_LEVER_X = 430, UI_EAT_LEVER_TOP = 120, UI_EAT_LEVER_PULL = 150,
    /* Drum pads, 3 x 2. */
    UI_DRUM_X = 24, UI_DRUM_Y = 24, UI_DRUM_W = 136, UI_DRUM_H = 190, UI_DRUM_GAP = 12,
    UI_DRUM_COLS = 3,
    /* Schulte board, 5 x 5. */
    UI_SCHULTE_X = 63, UI_SCHULTE_Y = 72, UI_SCHULTE_CELL = 66, UI_SCHULTE_GAP = 6,
    /* Lock screen: avatar on top, QR dots below on an 8 px module pitch. */
    UI_LOCK_AVATAR_X = 120, UI_LOCK_AVATAR_Y = 0,
    UI_LOCK_QR_X = 140, UI_LOCK_QR_Y = 254, UI_LOCK_QR_MODULE = 8,
    /* Timer: big digits, tap zone, preset row and reset pill. */
    UI_TIMER_TIME_Y = 104, UI_TIMER_TAP_TOP = 88, UI_TIMER_TAP_BOTTOM = 296,
    UI_TIMER_PRESET_Y = 316,
    UI_TIMER_RESET_X = 180, UI_TIMER_RESET_Y = 384, UI_TIMER_RESET_W = 120, UI_TIMER_RESET_H = 40,
    /* Grok: talk orb, status line and hint. The whole page is the talk button. */
    UI_GROK_CX = 240, UI_GROK_CY = 196, UI_GROK_ORB_R = 80, UI_GROK_STATUS_Y = 352, UI_GROK_HINT_Y = 390,
    /* Whack-a-mole: hole rims on a 3 x 3 grid; a hole's target covers the mole above its rim. */
    UI_MOLE_X0 = 90, UI_MOLE_DX = 150, UI_MOLE_RIM0 = 176, UI_MOLE_DY = 114,
    UI_MOLE_HIT_HALF_W = 70, UI_MOLE_HIT_ABOVE = 96, UI_MOLE_HIT_BELOW = 16,
    /* 2048: 4 x 4 board under a score row with a restart pill. */
    UI_2048_X = 52, UI_2048_Y = 60, UI_2048_CELL = 84, UI_2048_GAP = 8,
    UI_2048_NEW_X = 348, UI_2048_NEW_Y = 10, UI_2048_NEW_W = 80, UI_2048_NEW_H = 40,
    UI_SWIPE_PX = 36,
    /* Maze board: square, centred, at most this big. */
    UI_MAZE_TOP = 56, UI_MAZE_SPAN = 380,
    /* Water: interval chips, the glass (tap target) and the undo pill. */
    UI_WATER_CHIP_W = 96,
    UI_WATER_GLASS_X = 160, UI_WATER_GLASS_Y = 96, UI_WATER_GLASS_W = 160, UI_WATER_GLASS_H = 224,
    UI_WATER_UNDO_X = 364, UI_WATER_UNDO_Y = 336, UI_WATER_UNDO_W = 84, UI_WATER_UNDO_H = 40,
    /* Drink-water banner, over every scene. */
    UI_BANNER_X = 20, UI_BANNER_Y = 14, UI_BANNER_W = 440, UI_BANNER_H = 92,
    /* Token usage tabs. */
    UI_TOKEN_CHIP_W = 92,
    /* Home bar shown on every scene except Home. */
    UI_HOME_BAR_W = 120, UI_HOME_BAR_H = 6, UI_HOME_BAR_Y = 462,
};

/* Left edge of chip @p index in a centred row of @p count chips @p width wide. */
static inline int ui_chip_left(int count, int width, int index)
{
    return (UI_SCREEN_PX - (count * width + (count - 1) * UI_CHIP_GAP)) / 2 + index * (width + UI_CHIP_GAP);
}

/* Neutral palette (RGB). */
#define UI_COLOR_FG       {244, 242, 238, 255}
#define UI_COLOR_MUT      {139, 143, 152, 255}
#define UI_COLOR_DIM      {86, 90, 99, 255}
#define UI_COLOR_SURFACE1 {20, 20, 22, 255}
#define UI_COLOR_SURFACE2 {32, 33, 38, 255}
#define UI_COLOR_SURFACE3 {48, 50, 58, 255}
#define UI_COLOR_INK      {11, 11, 13, 255}
#define UI_COLOR_MISS     {255, 69, 58, 255}

/* Accent colours (RGB) shared with AI Passport where the app exists there. */
#define UI_ACCENT_PET     {245, 182, 91, 255}
#define UI_ACCENT_CLOCK   {38, 207, 230, 255}
#define UI_ACCENT_POMO    {254, 97, 92, 255}
#define UI_ACCENT_BREAK   {10, 213, 105, 255}
#define UI_ACCENT_FISH    {155, 64, 229, 255}
#define UI_ACCENT_EAT     {252, 231, 54, 255}
#define UI_ACCENT_DICE    {255, 138, 76, 255}
#define UI_ACCENT_DRUM    {255, 79, 156, 255}
#define UI_ACCENT_SCHULTE {77, 148, 255, 255}
#define UI_ACCENT_SOUND   {45, 212, 191, 255}
#define UI_ACCENT_TIMER   {167, 139, 250, 255}
#define UI_ACCENT_GROK    {226, 232, 240, 255}
#define UI_ACCENT_WATER   {56, 189, 248, 255}
#define UI_ACCENT_TOKEN   {217, 119, 87, 255}
#define UI_ACCENT_MOLE    {132, 204, 22, 255}
#define UI_ACCENT_2048    {129, 140, 248, 255}
#define UI_ACCENT_MAZE    {45, 212, 191, 255}
