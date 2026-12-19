# app_game

Potato's behaviour model: picks what the cat does from touch, accelerometer and
microphone level, keeps a 0..100 mood and drives the Codex v2 pet animation rows
with their original frame durations. Pure C; no Engine, RTOS, display or audio
dependency, so the same rules run in the Host simulator and on the device.

| File | Responsibility |
| --- | --- |
| `app_game.c` | Modes, priorities, mood, movement, snapshot |
| `app_game_anim.c` | Row timing (idle 280/110/110/140/140/320 ms, …) |
| `app_game_sense.c` | Tap/stroke/swipe/look gestures, sound and motion detectors |

```c
app_game_handle_t game = NULL;
const app_game_config_t config = {480, 480, 30, 0}; /* pixels, Hz, seed */
if (app_game_create(&config, &game) == APP_GAME_OK) {
    app_game_pointer(game, 200, 300, true);  /* touch, pixels */
    app_game_motion(game, 0.0f, 0.0f, 1.0f); /* accelerometer, g */
    app_game_sound(game, -60.0f);            /* microphone level, dBFS */
    app_game_update(game);                   /* one fixed tick */
    app_game_snapshot_t snapshot = app_game_read(game);
    (void)snapshot;
    app_game_destroy(&game);
}
```

Reactions, highest priority first: shake → dizzy (`failed`); clap → startled
(`jumping`); stroke on the cat → petted (`running` row: licking/lying, purr,
hearts); fast horizontal swipe → runs across and back; finger off the cat or
resting → looks toward it (16 directions); tap on the cat → waves; sustained loud
noise → upset (`failed`); voice chat (`app_game_chat`) → listening (`waiting`),
thinking (`review`) or answering (`waving`); talking → listens (`waiting`); tilt → walks toward the
low side; long without company → asks for attention (`waiting` + nudge);
otherwise idle with mood-dependent fidgets.

Sound uses an adaptive noise floor: talking is a level 9 dB above the floor in
at least 7 of the last 12 ticks; a clap rises 18 dB, exceeds -24 dBFS and falls
12 dB within two ticks; "too loud" is -14 dBFS for 1.5 s. Thresholds are named
constants in `app_game_sense.c` and still need tuning on the device.

The creator owns the handle and serializes every call on one loop; no locks,
waits or allocation except create/destroy. Haptic and heart requests are counters
in the snapshot so an adapter can consume each event exactly once.
