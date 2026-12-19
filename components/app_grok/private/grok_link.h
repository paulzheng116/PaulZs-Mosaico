// SPDX-License-Identifier: Apache-2.0
#pragma once
/* LAN link to the Mac bridge: UDP broadcast discovery, then one TCP stream of
 * frames [type:u8][length:u16 LE][payload]. One link task owns the sockets.
 *
 *   device -> bridge                     bridge -> device
 *   0x01 HELLO  JSON {device,mac,proto}  0x81 READY      JSON (bridge info)
 *   0x02 AUDIO  PCM16 16 kHz mono        0x82 AUDIO      [turn] PCM16 24 kHz mono
 *   0x03 TALK   [turn] finger down       0x83 TURN_END   [turn] answer finished
 *   0x04 SEND   [turn] finger up         0x84 ERROR      [turn][code]
 *   0x05 CANCEL [turn]                   0x86 PONG
 *   0x06 PING
 *
 * Error codes: GROK_LINK_ERR_*; turn 0 means the link itself (for example the
 * bridge refused this device). The bridge only answers its paired device. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "grok_ring.h"

enum {
    GROK_LINK_PORT = 47823,           /* UDP discovery and TCP stream. */
    GROK_FRAME_HELLO = 0x01,
    GROK_FRAME_AUDIO_UP = 0x02,
    GROK_FRAME_TALK = 0x03,
    GROK_FRAME_SEND = 0x04,
    GROK_FRAME_CANCEL = 0x05,
    GROK_FRAME_PING = 0x06,
    GROK_FRAME_READY = 0x81,
    GROK_FRAME_AUDIO_DOWN = 0x82,
    GROK_FRAME_TURN_END = 0x83,
    GROK_FRAME_ERROR = 0x84,
    GROK_FRAME_PONG = 0x86,
    GROK_LINK_ERR_FAILED = 1,
    GROK_LINK_ERR_NO_KEY = 2,
    GROK_LINK_ERR_QUOTA = 3,
    GROK_LINK_ERR_NOT_PAIRED = 4,
};

typedef enum {
    GROK_LINK_NO_WIFI = 0,
    GROK_LINK_SEARCHING,
    GROK_LINK_UP,
} grok_link_state_t;

/* Callbacks run on the link task. on_audio may wait for buffer space. */
typedef struct {
    void (*on_audio)(uint8_t turn, const uint8_t *pcm, size_t bytes);
    void (*on_turn_end)(uint8_t turn);
    void (*on_error)(uint8_t turn, uint8_t code);
} grok_link_handlers_t;

/** Start the link task; @p uplink carries microphone PCM to send. */
esp_err_t grok_link_start(const grok_link_handlers_t *handlers, grok_ring_t *uplink);
/** Stop the task and close the sockets. Returns false if the task did not end
 * in time; it may then still use the handlers and the ring. Safe when not started. */
bool grok_link_stop(void);
grok_link_state_t grok_link_state(void);
/** Queue a TALK, SEND or CANCEL frame. A SEND goes out after the microphone
 * audio already in the uplink ring; a CANCEL drops that audio instead. */
bool grok_link_command(uint8_t frame, uint8_t turn);
