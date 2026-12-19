# app_launcher

Pure C launcher logic shared by the Host simulator and the device. No drawing,
no hardware, no allocation; the runtime loop is the single owner of every struct.

| File | Responsibility |
| --- | --- |
| `app_shell.c` | Scenes (lock screen, Home, Potato, clock, pomodoro, wooden fish, what-to-eat, dice, drum pads, Schulte grid, timer, Grok voice chat, drink water, token usage, whack-a-mole, 2048, tilt maze), the 2x2 Home grid with left/right paging (4 pages), tile taps, the bottom-edge swipe that returns Home and the lock screen: boot starts locked, a swipe up from the bottom 120 px unlocks back to the previous scene, and Home or an interactive tool locks after 2 min without touches (pet, clock, pomodoro, timer, token usage and the tilt-played maze never auto-lock); a lock screen left untouched for 5 min gives way to the pet so the static QR does not burn into the AMOLED |
| `app_pomo.c` | Pomodoro: 15/25/45/60 min focus, 5 min break, keeps counting off-screen |
| `app_fish.c` | Wooden fish counter and 900 ms combo window |
| `app_eat.c` | Meal menus (from AI Passport), meal by hour, slot-machine reel: two full turns plus the offset to a random other dish, quartic ease-out over 3 s |
| `app_dice.c` | One to five dice; a roll tumbles 10 slowing steps (~1.3 s) |
| `app_schulte.c` | 5x5 Schulte board, timing from the tap on 1, best time until power-off |
| `app_key.c` | The board's AI key, sampled once per frame: single press (no second press within 300 ms), double press, long press (600 ms, reported while held) |
| `app_timer.c` | Countdown (1/3/5/10 min presets) and stopwatch, both running off-screen; a finished countdown rings 4 times, 3 s apart, until tapped |
| `app_water.c` | Cups today against a goal of 8 (lost at midnight and power-off); a reminder banner 30/45/60/90 min after the last cup, repeating every 15 min, only 9:00-21:59 once the clock is known and never past the goal; undo within 6 s |
| `app_token.c` | Parser for the Mac bridge's `GET /v1/token` JSON (three views, 7 days, 5 h window) and the 万/亿 number format |
| `app_mole.c` | Whack-a-mole: 45 s round on 3x3 holes, moles come faster and stay shorter as it goes (up to three at once), gold moles score 3, an escaped mole breaks the combo; best score until power-off |
| `app_2048.c` | 4x4 2048 with slide records for animation; a new tile is a 4 one time in ten; best score until power-off |
| `app_maze.c` | Tilt maze: depth-first maze from 5x5 rooms growing to 9x9, ball physics in block units (gravity 30 blocks/s² per g, drag, wall bounce), next level 1.4 s after the goal |
| `app_weather.c` | Clock/weather view models and WMO code text |

Pointer contract: `app_shell_pointer()` returns `APP_SHELL_FORWARD` only for
touches that started inside a scene and outside the bottom 44 px strip; the
caller delivers those samples (press, moves and release) to the scene.
A swipe that starts in the strip returns Home after 150 px of travel, or on a
release after at least 60 px within 900 ms. Home tiles open on release when the
finger stayed within 16 px. Times are monotonic milliseconds supplied by the caller.
