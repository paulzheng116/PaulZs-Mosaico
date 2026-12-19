// SPDX-License-Identifier: Apache-2.0
#include "include/app_shell.h"

#include <stdlib.h>

enum {
    TAP_SLOP_PX = 16,         /* Finger travel still counted as a tap. */
    DRAG_SLOP_PX = 14,        /* Horizontal travel that starts a page drag. */
    PAGE_SWIPE_PX = 60,       /* Drag needed to flip a page on release. */
    EDGE_COMMIT_PX = 150,     /* Edge swipe returns Home mid-gesture. */
    EDGE_RELEASE_PX = 60,     /* ...or on release after at least this far. */
    EDGE_MAX_MS = 900,        /* Release rule only for a deliberate flick. */
    PAGE_EASE_PER_S = 14,     /* Exponential slide rate. */
    LOCK_COMMIT_PX = 160,     /* Unlock swipe opens mid-gesture... */
    LOCK_RELEASE_PX = 70,     /* ...or on a quick release after at least this far. */
    LOCK_IDLE_MS = 120000,    /* Untouched this long on Home or a tool: lock. */
    LOCK_TO_PET_MS = 300000,  /* Lock screen untouched this long: show the pet. */
    LOCK_EASE_PER_S = 12,     /* Lock layer slide rate (exponential)... */
    LOCK_MIN_PX_PER_S = 900,  /* ...with a floor so the unlock always finishes. */
};
#define RUBBER_FACTOR 0.35f   /* Drag resistance past the first/last page. */
#define PAGE_SNAP 0.002f

static const app_scene_t TILE_SCENES[APP_SHELL_TILES] = {
    APP_SCENE_PET, APP_SCENE_CLOCK, APP_SCENE_POMO, APP_SCENE_FISH,
    APP_SCENE_EAT, APP_SCENE_DICE, APP_SCENE_DRUM, APP_SCENE_SCHULTE,
    APP_SCENE_TIMER, APP_SCENE_GROK, APP_SCENE_WATER, APP_SCENE_TOKEN,
    APP_SCENE_MOLE, APP_SCENE_2048, APP_SCENE_MAZE,
};

static const char *const SCENE_NAMES[APP_SCENE_COUNT] = {
    "home", "pet", "clock", "pomo", "fish", "eat",
    "dice", "drum", "schulte", "timer", "grok", "water", "token", "mole", "2048", "maze",
    "lock",
};

void app_shell_init(app_shell_t *shell, app_scene_t first)
{
    if (!shell) {
        return;
    }
    const app_scene_t scene = (unsigned)first < APP_SCENE_COUNT ? first : APP_SCENE_HOME;
    *shell = (app_shell_t) {
        .scene = scene,
        .resume = APP_SCENE_HOME,
        .pressed_tile = -1,
        .lock_px = scene == APP_SCENE_LOCK ? 0.0f : (float)APP_SHELL_SCREEN_PX,
    };
}

app_scene_t app_shell_tile_scene(int tile)
{
    return tile >= 0 && tile < APP_SHELL_TILES ? TILE_SCENES[tile] : APP_SCENE_HOME;
}

const char *app_shell_scene_name(app_scene_t scene)
{
    return (unsigned)scene < APP_SCENE_COUNT ? SCENE_NAMES[scene] : "?";
}

void app_shell_tile_origin(int tile, float page_pos, float *x, float *y)
{
    const int page = tile / APP_SHELL_TILES_PER_PAGE;
    const int slot = tile % APP_SHELL_TILES_PER_PAGE;
    const int step = APP_SHELL_TILE_PX + APP_SHELL_TILE_GAP_PX;
    if (x) {
        *x = (float)(APP_SHELL_GRID_LEFT + (slot % 2) * step) +
             ((float)page - page_pos) * APP_SHELL_SCREEN_PX;
    }
    if (y) {
        *y = (float)(APP_SHELL_GRID_TOP + (slot / 2) * step);
    }
}

static int tile_at(const app_shell_t *shell, int x, int y)
{
    for (int tile = shell->page * APP_SHELL_TILES_PER_PAGE;
            tile < APP_SHELL_TILES && tile < (shell->page + 1) * APP_SHELL_TILES_PER_PAGE; ++tile) {
        float left = 0.0f;
        float top = 0.0f;
        app_shell_tile_origin(tile, (float)shell->page, &left, &top);
        if (x >= left && x < left + APP_SHELL_TILE_PX && y >= top && y < top + APP_SHELL_TILE_PX) {
            return tile;
        }
    }
    return -1;
}

static void emit(app_shell_t *shell, app_shell_feedback_t feedback)
{
    shell->feedback = feedback;
    ++shell->feedback_seq;
}

static void set_scene(app_shell_t *shell, app_scene_t scene)
{
    if (shell->scene != scene) {
        shell->scene = scene;
        ++shell->scene_seq;
    }
}

void app_shell_lock(app_shell_t *shell)
{
    if (!shell || shell->scene == APP_SCENE_LOCK) {
        return;
    }
    shell->resume = shell->scene;
    shell->lock_px = 0.0f;
    shell->lock_ms = 0;
    shell->pressed_tile = -1;
    shell->home_drag = false;
    shell->drag_px = 0.0f;
    set_scene(shell, APP_SCENE_LOCK);
}

void app_shell_summon(app_shell_t *shell, app_scene_t scene)
{
    if (!shell || scene == APP_SCENE_LOCK || (unsigned)scene >= APP_SCENE_COUNT) {
        return;
    }
    shell->idle_ms = 0;
    shell->lock_ms = 0;
    shell->pressed_tile = -1;
    shell->home_drag = false;
    shell->lock_drag = false;
    shell->drag_px = 0.0f;
    set_scene(shell, scene);
}

void app_shell_open(app_shell_t *shell, app_scene_t scene)
{
    if (!shell || (unsigned)scene >= APP_SCENE_COUNT) {
        return;
    }
    if (scene == APP_SCENE_LOCK) {
        app_shell_lock(shell);
        return;
    }
    shell->lock_px = (float)APP_SHELL_SCREEN_PX;
    set_scene(shell, scene);
}

/* Ambient pages (pet, clock, pomodoro, timer, token usage) stay up while someone
 * watches them; the maze is played by tilting, without touches. */
static bool auto_locks(app_scene_t scene)
{
    switch (scene) {
    case APP_SCENE_PET:
    case APP_SCENE_CLOCK:
    case APP_SCENE_POMO:
    case APP_SCENE_TIMER:
    case APP_SCENE_TOKEN:
    case APP_SCENE_MAZE:
    case APP_SCENE_LOCK:
        return false;
    default:
        return true;
    }
}

static void unlock(app_shell_t *shell)
{
    shell->unlocked = true;
    set_scene(shell, shell->resume);
    emit(shell, APP_SHELL_FEEDBACK_UNLOCK);
}

static float rubber_drag(const app_shell_t *shell, int dx)
{
    const bool past_first = shell->page == 0 && dx > 0;
    const bool past_last = shell->page == APP_SHELL_PAGES - 1 && dx < 0;
    return (past_first || past_last) ? dx * RUBBER_FACTOR : (float)dx;
}

static app_shell_route_t touch_down(app_shell_t *shell, int x, int y, uint32_t now_ms)
{
    shell->down = true;
    shell->start_x = shell->last_x = (int16_t)x;
    shell->start_y = shell->last_y = (int16_t)y;
    shell->start_ms = now_ms;
    shell->idle_ms = 0;
    shell->lock_ms = 0;
    shell->edge = shell->forward = shell->home_drag = shell->went_home = false;
    shell->lock_drag = shell->unlocked = false;
    if (shell->scene == APP_SCENE_LOCK) {
        shell->lock_drag = y >= APP_SHELL_SCREEN_PX - APP_SHELL_LOCK_ZONE_PX;
        return APP_SHELL_CONSUMED;
    }
    if (shell->scene == APP_SCENE_HOME) {
        shell->pressed_tile = (int8_t)tile_at(shell, x, y);
        return APP_SHELL_CONSUMED;
    }
    if (y >= APP_SHELL_SCREEN_PX - APP_SHELL_EDGE_ZONE_PX) {
        shell->edge = true;
        shell->edge_pull_px = 0.0f;
        return APP_SHELL_CONSUMED;
    }
    shell->forward = true;
    return APP_SHELL_FORWARD;
}

static void go_home(app_shell_t *shell)
{
    set_scene(shell, APP_SCENE_HOME);
    shell->went_home = true;
    emit(shell, APP_SHELL_FEEDBACK_HOME);
}

static app_shell_route_t touch_move(app_shell_t *shell, int x, int y)
{
    shell->last_x = (int16_t)x;
    shell->last_y = (int16_t)y;
    if (shell->lock_drag) {
        /* The layer follows the finger; after unlocking it slides off by itself. */
        if (!shell->unlocked) {
            const int pull = shell->start_y - y;
            shell->lock_px = pull > 0 ? (float)pull : 0.0f;
            if (pull >= LOCK_COMMIT_PX) {
                unlock(shell);
            }
        }
        return APP_SHELL_CONSUMED;
    }
    if (shell->edge) {
        const int pull = shell->start_y - y;
        shell->edge_pull_px = pull > 0 ? (float)pull : 0.0f;
        if (!shell->went_home && pull >= EDGE_COMMIT_PX) {
            go_home(shell);
        }
        return APP_SHELL_CONSUMED;
    }
    if (shell->forward) {
        return APP_SHELL_FORWARD;
    }
    if (shell->scene == APP_SCENE_HOME) {
        const int dx = x - shell->start_x;
        if (!shell->home_drag && abs(dx) > DRAG_SLOP_PX) {
            shell->home_drag = true;
            shell->pressed_tile = -1;
        }
        if (shell->home_drag) {
            shell->drag_px = rubber_drag(shell, dx);
        } else if (abs(y - shell->start_y) > TAP_SLOP_PX) {
            shell->pressed_tile = -1;
        }
    }
    return APP_SHELL_CONSUMED;
}

static void home_release(app_shell_t *shell)
{
    if (shell->home_drag) {
        const int dx = shell->last_x - shell->start_x;
        /* Fold the finger offset into the animated position so nothing jumps. */
        shell->page_pos -= shell->drag_px / APP_SHELL_SCREEN_PX;
        shell->drag_px = 0.0f;
        if (dx <= -PAGE_SWIPE_PX && shell->page + 1 < APP_SHELL_PAGES) {
            ++shell->page;
            emit(shell, APP_SHELL_FEEDBACK_PAGE);
        } else if (dx >= PAGE_SWIPE_PX && shell->page > 0) {
            --shell->page;
            emit(shell, APP_SHELL_FEEDBACK_PAGE);
        }
    } else if (shell->pressed_tile >= 0 &&
               tile_at(shell, shell->last_x, shell->last_y) == shell->pressed_tile &&
               abs(shell->last_x - shell->start_x) <= TAP_SLOP_PX &&
               abs(shell->last_y - shell->start_y) <= TAP_SLOP_PX) {
        set_scene(shell, app_shell_tile_scene(shell->pressed_tile));
        emit(shell, APP_SHELL_FEEDBACK_OPEN);
    }
    shell->pressed_tile = -1;
    shell->home_drag = false;
}

static app_shell_route_t touch_up(app_shell_t *shell, uint32_t now_ms)
{
    shell->down = false;
    if (shell->lock_drag) {
        shell->lock_drag = false;
        if (!shell->unlocked && shell->start_y - shell->last_y >= LOCK_RELEASE_PX &&
                now_ms - shell->start_ms <= EDGE_MAX_MS) {
            unlock(shell);
        }
        return APP_SHELL_CONSUMED;
    }
    if (shell->edge) {
        shell->edge = false;
        shell->edge_pull_px = 0.0f;
        if (!shell->went_home && shell->start_y - shell->last_y >= EDGE_RELEASE_PX &&
                now_ms - shell->start_ms <= EDGE_MAX_MS) {
            go_home(shell);
        }
        return APP_SHELL_CONSUMED;
    }
    if (shell->forward) {
        shell->forward = false;
        return APP_SHELL_FORWARD;
    }
    if (shell->scene == APP_SCENE_HOME) {
        home_release(shell);
    }
    return APP_SHELL_CONSUMED;
}

app_shell_route_t app_shell_pointer(app_shell_t *shell, int x, int y, bool pressed, uint32_t now_ms)
{
    if (!shell) {
        return APP_SHELL_CONSUMED;
    }
    if (pressed && !shell->down) {
        return touch_down(shell, x, y, now_ms);
    }
    if (!shell->down) {
        return APP_SHELL_CONSUMED;  /* Stray release or move without a press. */
    }
    /* Release samples may carry stale coordinates; decide from the last move. */
    return pressed ? touch_move(shell, x, y) : touch_up(shell, now_ms);
}

static void lock_update(app_shell_t *shell, uint32_t dt_ms)
{
    if (!shell->down) {
        shell->idle_ms = shell->idle_ms > UINT32_MAX - dt_ms ? UINT32_MAX : shell->idle_ms + dt_ms;
        if (shell->idle_ms >= LOCK_IDLE_MS && auto_locks(shell->scene)) {
            app_shell_lock(shell);
        } else if (shell->scene == APP_SCENE_LOCK) {
            shell->lock_ms = shell->lock_ms > UINT32_MAX - dt_ms ? UINT32_MAX : shell->lock_ms + dt_ms;
            if (shell->lock_ms >= LOCK_TO_PET_MS) {
                set_scene(shell, APP_SCENE_PET);   /* The lock layer slides off over it. */
            }
        }
    }
    float k = (float)dt_ms * LOCK_EASE_PER_S / 1000.0f;
    if (k > 1.0f) {
        k = 1.0f;
    }
    const float screen = (float)APP_SHELL_SCREEN_PX;
    if (shell->scene == APP_SCENE_LOCK) {
        if (!shell->lock_drag) {
            shell->lock_px -= shell->lock_px * k;   /* Spring back after a short swipe. */
            if (shell->lock_px < 0.5f) {
                shell->lock_px = 0.0f;
            }
        }
    } else if (shell->lock_px < screen) {
        float step = (screen - shell->lock_px) * k;
        const float floor_px = (float)(LOCK_MIN_PX_PER_S * dt_ms) / 1000.0f;
        if (step < floor_px) {
            step = floor_px;
        }
        shell->lock_px = shell->lock_px + step < screen ? shell->lock_px + step : screen;
    }
}

void app_shell_update(app_shell_t *shell, uint32_t dt_ms)
{
    if (!shell) {
        return;
    }
    const float target = (float)shell->page;
    float k = (float)dt_ms * PAGE_EASE_PER_S / 1000.0f;
    if (k > 1.0f) {
        k = 1.0f;
    }
    shell->page_pos += (target - shell->page_pos) * k;
    if (shell->page_pos - target < PAGE_SNAP && target - shell->page_pos < PAGE_SNAP) {
        shell->page_pos = target;
    }
    lock_update(shell, dt_ms);
}

app_shell_snapshot_t app_shell_read(const app_shell_t *shell)
{
    if (!shell) {
        return (app_shell_snapshot_t) {.pressed_tile = -1};
    }
    return (app_shell_snapshot_t) {
        .scene = shell->scene,
        .page_pos = shell->page_pos - shell->drag_px / APP_SHELL_SCREEN_PX,
        .pressed_tile = shell->pressed_tile,
        .edge_pull_px = shell->edge_pull_px,
        .lock_px = shell->lock_px,
        .scene_seq = shell->scene_seq,
        .feedback_seq = shell->feedback_seq,
        .feedback = shell->feedback,
    };
}
