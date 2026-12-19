# app_game_runtime

Composes `app_game` with the Engine's native/Host module ABI, input translation,
rendering and diagnostic JSON. The same implementation runs on both platforms.
It depends publicly on `examples_common` for the Engine ABI type, privately on
`app_game` and Raylib Lite. The model never depends back on this adapter.

```c
const raylib_lite_game_module_v1_t *module = app_game_runtime_module();
/* The Engine allocates module->state_size and drives the documented lifecycle. */
```

The getter returns an immutable borrowed descriptor without errors or timeouts.
The Engine allocates zeroed `state_size` bytes per instance and retains them through
shutdown. That storage holds one owned opaque model handle. Shutdown releases it,
including after partial initialization. Callbacks run serially on the owning
loop, never from an ISR or after shutdown. State/input remain valid for each call.

`initialize` borrows nullable `asset_root` for the call to load `potato.atlas`,
returning 0 on success or -1 on model allocation, configuration or missing-asset failure. `render`
returns 0 on a submitted frame, -1 if unavailable. `state_json` borrows output;
capacity counts bytes including NUL, while its result excludes NUL. It returns -1
for NULL output, zero capacity or truncation. Other results follow Engine ABI v1.

Callbacks do not wait on worker tasks. Initialization and rendering use Engine
scheduling with no additional deadline. Its single drawing context permits one
active renderer; model instances remain isolated.

Project identity, viewport pixels and tick frequency (Hz) live in
`private/game_config.h`; this directory is never exported to another component.
Keep gameplay in `app_game`, launcher logic in `app_launcher`, platform
translation here and drawing in `app_game_view.c` (pet: 2x atlas sprite, mood
hearts, floating hearts), `app_ui_view.c` (Home tiles, clock/weather,
pomodoro, wooden fish, the what-to-eat slot-machine reel, home bar and scene
fade) and `app_ui_view_apps.c` (pixel-art dice, drum pads, Schulte grid,
timer, lock screen), `app_ui_view_games.c` (whack-a-mole, 2048, tilt maze) and
`app_ui_view_info.c` (drink water, its banner, token usage). `app_ui_scenes.c` turns forwarded touches and the accelerometer into
tool actions, haptic requests and sound cues; `app_ui_layout.h` holds the shared
touch targets and palette. Dice (1 to 5) roll on a tap or one jolt of at least 0.6 g. Text comes from pre-rendered glyph atlases (`app_ui_text.c`,
generated table `private/ui_glyphs.h`); after changing on-screen strings run
`python assets_src/make_ui_glyphs.py` or new characters render as gaps.
The pet model is paused while another scene is shown. Boot opens the lock
screen: the owner's avatar (`lock.atlas`, opaque 240x240) over a QR code that
`ui_draw_lock` draws as dots from the module table in `private/lock_qr.h`, so no
QR image is stored. Rebuild both with `python assets_src/make_lock_assets.py <cover.png>`.
The AI key (GPIO7, active low) works from any page: a press calls the pet out
(the lock screen slides off over it) and a long press locks; a double press
counts as a press. On the pet page a press talks to Grok: one press listens,
the next sends, and a press while Grok thinks or answers interrupts it and
listens again. The cat acts the turn out (`app_game_chat`) and a pill at the top
shows the state. The Grok link stays open on the pet and Grok pages and closes
on any other page.

Device only (`RAYLIB_LITE_GAME_NATIVE`): haptics through `native_feedback`
(pet: tap, startle, dizzy, nudge, purr pulses while petted; launcher: tile open,
go Home, page flip, buttons, fish knocks, reel and dice steps, drum hits,
Schulte misses, pomodoro and countdown alarms), the LEDC
fade service the board's motor driver needs, microphone level from
`app_pet_mic`, and wall clock/weather from `app_net` (`TZ` is set to CST-8 here).
The drink-water banner is drawn over every scene, the lock screen included; a
touch that starts on it logs a cup and never reaches the shell. 2048 moves on a
36 px swipe; the maze ball rolls against the accelerometer reading
(`MAZE_RIGHT_SIGN` / `MAZE_DOWN_SIGN` in `app_ui_scenes.c`; flip one if the ball
rolls uphill). Whack-a-mole and the maze only run while shown; leaving
whack-a-mole mid-round drops that round.
Sound scenes (wooden fish, what-to-eat, dice, drum pads, timer, whack-a-mole,
2048, maze; the games reuse existing cues) hold the
speaker while shown and load only their own cues (`app_scene_sound.c`).
Entering what-to-eat plays the 15 s `fish_kungfu.sound` once (it fades out at
its end) and every wooden fish knock adds `fish_knock.sound`; the reel ticks and chimes, dice
rattle and land, each pad plays its drum, and a finished countdown rings up to
four times while the timer page is shown (elsewhere it only vibrates).
Rebuild the fish WAVs with `python assets_src/make_fish_sounds.py <ringtone>`
and the other cues with `python assets_src/make_ui_sounds.py`. The speaker and
the microphone share the ES8311 clock pins, so they take turns: the microphone
is off while a sound scene is on screen and back for the pet. The Host shows its own clock, fixed sample weather and token usage, plays no
sound and seeds the dice, reel and Schulte board with a fixed value. The accelerometer's lateral axis is `value_x` times
`GAME_IMU_LATERAL_SIGN`; flip the sign if tilting right walks the cat left.

Host simulator stand-ins (browser key or scenario action code): A/D (0/1) tilt,
W/Space (2) clap, S (5, hold) talk, F (6, hold) too loud, Q (8) AI key, E (9) shake.
Apple clang 21 rejects upstream Engine formatting under `-Werror`; a local `cc`
wrapper adding `-Wno-misleading-indentation` ahead in `PATH` works around it.

The current Engine Host runner accepts source lists but cannot declare component
include directories. Source files therefore reference application **public**
headers by relative path, while firmware also declares explicit CMake dependencies.
No private headers cross component boundaries and no third-party runner is patched.
