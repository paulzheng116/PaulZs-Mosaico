# Mosaico · Potato

ESP-Mosaico 桌宠、小游戏和 Grok 实时语音。按 AI 键唤起 Potato，Mac 端的[语音桥接](tools/README.md)支持系统 HTTP CONNECT 代理。请仅在可信局域网运行。Token 用量页由同目录的 [`passport_bridge.py`](tools/README.md#passport_bridgepy--mac-data-service-for-the-token-page) 提供数据。

<p align="center">
  <img src="screenshots/potato.png" width="32%" alt="Potato 桌宠">
  <img src="screenshots/home.png" width="32%" alt="应用首页">
  <img src="screenshots/maze.png" width="32%" alt="重力迷宫">
  <br>
  <sub>桌宠、应用首页与重力迷宫（模拟器截图）</sub>
</p>

## 安装到开发工作区

    git clone https://github.com/esp-mosaico/esp-mosaico-vibe.git
    cd esp-mosaico-vibe
    git checkout 1fbf0f704e8a30d2acdc7d4416d5895cfc96dd45
    git submodule update --init --recursive
    git clone https://github.com/paulzheng116/PaulZs-Mosaico.git projects/potato
    python -m pip install Pillow
    python projects/potato/assets_src/prepare_potato_cells.py

按上游说明准备 ESP-IDF 后再执行下方构建命令。公开版锁屏使用 Potato 图标和作者 GitHub 二维码。原创代码采用 Apache-2.0，第三方文件沿用原许可。Noto Sans CJK 字形采用 SIL OFL 1.1，见 NOTO-LICENSE.txt。

## Desk pet

Potato, a five-year-old Abyssinian cat, as an ESP-Mosaico desk pet. It keeps the
original Codex v2 pet animations (`assets_src/spritesheet.webp`, 8x11 cells of
192x208) and reacts to touch, voice level, tilt and shaking, with vibration
feedback. Raylib Lite Engine draws it; the same model runs in the Host simulator.

`assets_src/prepare_potato_cells.py` pads each cell onto a black square cropped to 198x198
before packing (`potato_atlas.json`, 73 opaque frames, about 6.6 MiB embedded).

The device boots into a lock screen (swipe up) and then a Home screen with
2x2 tiles over four pages: Potato, clock + weather (Shenzhen Nanshan,
Open-Meteo), pomodoro, wooden fish, what-to-eat, dice, drum pads, Schulte grid,
timer, drink water, token usage (needs `tools/passport_bridge.py` running on a Mac
on the same Wi-Fi), whack-a-mole, 2048 and a tilt maze. Swipe up from the bottom edge to return Home. Chinese text uses
glyph atlases rendered from Noto Sans CJK SC Medium by
`assets_src/make_ui_glyphs.py` (about 2.2 MiB; outputs are committed).

The Grok tile is push-to-talk voice chat with xAI Grok: hold anywhere on the page
to talk, release to hear the answer, hold again to interrupt. The board talks to
`tools/grok_bridge.py` on a Mac on the same LAN, which keeps the xAI API key; see
`tools/README.md`. The Host simulator scripts a stand-in turn instead.

From the workspace root:

```sh
python mosaico.py game sim --project projects/potato
python mosaico.py game sim --project projects/potato --headless --frames 120
python mosaico.py game build --project projects/potato
python mosaico.py iris system-update --project projects/potato
```

Run `python mosaico.py recover` before first installation on a blank or unverified
device. New applications, changed layouts or external resources use
`iris system-update`. The immutable Vibe Mode partitions and OTA routing are
already configured; the engine starts Iris and accepts the image after its first
frame. USB High-Speed remains owned by Iris. Physical input/display behavior
still requires device validation after Host checks.

To add an Iris UART link, run from the generated project directory with ESP-IDF
activated:

```sh
idf.py -B build-uart -D SDKCONFIG_DEFAULTS=sdkconfig.uart.defaults build
```

For USB Serial/JTAG, replace `uart` with `usj` in the build directory and overlay
filename. The game CMake helper loads its base defaults before the selected
overlay. These optional overlays retain the default transports. UART uses the
UART0 console pins at 115200 baud. Separate build directories keep each generated
`sdkconfig` independent; changing defaults does not override an existing config.

- `components/app_game`: pure C pet behaviour, gestures, sound/motion detection.
- `components/app_launcher`: pure C Home grid, scene switching and edge swipe, pomodoro,
  wooden fish, what-to-eat and weather text.
- `components/app_net`: device-only Wi-Fi (settings from Vibe Mode), SNTP and weather fetch.
- `components/app_game_runtime`: Engine input/lifecycle adapter, rendering, haptics and JSON.
- `components/app_pet_mic`: device-only ES8311 microphone level meter; an optional sink
  receives the blocks (Grok push-to-talk) and it returns the shared clock pins to the speaker.
- `components/app_grok`: device-only Grok link (bridge discovery, uplink/downlink audio, speaker).
- `tools/grok_bridge.py`: Mac bridge to the xAI realtime voice API (standard library only).
- `tools/passport_bridge.py`: Mac data service for the token page (standard library only).
- `components/app_game_runtime/private/game_config.h`: identity, pixel dimensions
  and tick frequency; never included by another component.
- `main/game_entry.c`: selects the adapter for the unchanged Engine module ABI.
- `game.sim.json`: explicit list of the same sources used by the Host module.

Dependencies flow `main -> app_game_runtime -> app_game`, with the Engine as a
platform dependency of the runtime. The model never depends on its caller or on
rendering. Public headers live under each component's `include/`; internal state
and configuration stay private. Component READMEs document contracts and usage.

Keep new application components cohesive and prefixed `app_`; keep dependencies
acyclic and entry points limited to composition/startup. Exchange handles and
value snapshots, never extern business globals or private structures. Keep public
API comments within three lines; put detailed contracts in the component README
and document units/ranges beside fields. Add an
abstraction only when a concrete independent responsibility requires it.
Third-party code retains upstream names. Pins and workspace overrides live in
`main/idf_component.yml` and the root CMake configuration. Apply local patches in
a dedicated dependency checkout selected by `override_path`; never edit
`managed_components/` in place. The prefix hook checks naming;
code review and behavior tests establish architectural and API correctness.

Git, editor and hook entry files stay at the root; format rules, project policy
and hook setup instructions live in `tools/quality/`.

Host state exposes `phase`, `tick`, `pointer_x`, `pointer_y`, `pointer_down` and
`state_hash` for automation. Touch/pointer input records coordinates without
drawing a cursor. Pause/resume/reset are wired for Host controls and replay;
there are no gameplay keyboard bindings yet. Add each new input behavior to the
shared model and map it from the device and Host adapters.

Host needs a C compiler and Pillow, and uses the same C renderer as firmware.
Firmware needs the pinned workspace ESP-IDF and initialized BSP and utils.
The CLI downloads the pinned Engine tools and Registry runtime on demand, and
prepares missing Board Manager code before compiling; no manual `idf.py bmgr`
step is needed. Existing product Board configurations are checked and preserved.
Before using any other Raylib API, check the engine's supported public headers.
