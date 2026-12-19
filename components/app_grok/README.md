# app_grok

Device-only push-to-talk chat with xAI Grok through the Mac bridge
(`tools/grok_bridge.py`). The Host simulator never builds it; the runtime scripts
a stand-in turn there.

The runtime calls `app_grok_open()` when the Grok or pet page appears (the pet
page drives `hold` with the AI key: one press sets it, the next clears it),
`app_grok_update(hold, now, &status)` every tick and `app_grok_close()` before
any other scene takes the speaker. All three run on the update thread.

Phases: no Wi-Fi → searching (UDP broadcast every 2 s) → ready → listening while
`hold` is set → thinking once it clears → speaking → ready. A press while
thinking or speaking cancels the answer and starts a new turn. Presses under
300 ms are dropped (「按久一点再说」); talk is capped at 30 s; no audio within
15 s is a timeout. Bridge errors (no key, daily cap, not paired) show for 4 s.

Tasks and ownership:

- Update thread: phases, turn numbers (1..255), speaker open/close and
  microphone stop/start. The microphone and speaker share the ES8311 clock pins,
  so the microphone stops while Grok speaks and always restarts on close.
- `app_pet_mic` capture task: through the sink, writes 16 kHz mono PCM to the
  uplink ring (64 KiB, PSRAM) while listening, and publishes the voice level.
- `grok_link` task: owns the sockets, sends the uplink ring and writes answer
  audio to the downlink ring (512 KiB, PSRAM), waiting for room when it is full.
- `grok_play` task: while a DAC handle is published, writes 20 ms chunks at
  24 kHz (silence on underrun). Closing unpublishes the handle and waits for the
  task's iteration counter to move before closing the codec.

The rings are allocated on first open and kept, so no task can outlive its
buffer. Playback starts after 150 ms of buffered audio and the speaker closes
150 ms after the last sample. Volume 72, as the engine uses.
