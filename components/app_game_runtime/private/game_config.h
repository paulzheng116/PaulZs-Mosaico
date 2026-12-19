// SPDX-License-Identifier: Apache-2.0
#pragma once

#define GAME_NAME "potato"
/* Viewport dimensions in pixels; fixed update frequency in Hz. */
enum { GAME_WIDTH = 480, GAME_HEIGHT = 480, GAME_TICK_HZ = 30 };
enum { GAME_ACTION_PAUSE = 3, GAME_ACTION_RESET = 4 };

/* Host simulator stand-ins for the microphone and IMU (browser key / scenario
 * action code). Native builds use the real sensors and ignore these codes. */
enum {
    GAME_SIM_TILT_LEFT = 0,   /* A */
    GAME_SIM_TILT_RIGHT = 1,  /* D */
    GAME_SIM_CLAP = 2,        /* W / Space */
    GAME_SIM_TALK = 5,        /* S (hold) */
    GAME_SIM_LOUD = 6,        /* F (hold) */
    GAME_SIM_AI_KEY = 8,      /* Q (hold): the board's AI key */
    GAME_SIM_SHAKE = 9,       /* E */
    GAME_SIM_ACTION_CODES = 16,
};

/* Board accelerometer axis that points to the screen's right, and its sign.
 * Calibrated on the device; see components/app_game_runtime/README.md. */
enum { GAME_IMU_LATERAL_SIGN = 1 };
