# tools

## grok_bridge.py — Mac bridge for the Grok page

The Potato board never holds the xAI API key. While the Grok page is open it
finds this bridge on the LAN and streams push-to-talk audio to it; the bridge
talks to the xAI realtime voice API (`grok-voice-latest`) and streams the
spoken answer back. Python 3.9+ standard library only; no packages to install.

```sh
# once: store the key in the login Keychain (prompts; nothing is echoed)
security add-generic-password -s potato-grok -a xai -w

python3 tools/grok_bridge.py             # talk to Grok
python3 tools/grok_bridge.py --echo      # free test: plays back what you said
```

`XAI_API_KEY` in the environment takes precedence over the Keychain. The key is
read on demand and never logged, stored elsewhere or sent to the board.

Options: `--voice` (default `eve`), `--instructions`, `--model`,
`--daily-minutes` (cap on open xAI session time per day, default 30),
`--idle` (close the xAI session after N idle seconds, default 20),
`--port` (default 47823), `--config-dir`, `--reset-pairing`.

- **Pairing:** the first board that connects is remembered in
  `~/.config/potato-grok/pairing.json` (trust on first use, by Wi-Fi MAC); others
  are refused and the board shows 「桥接已绑定别的设备」. `--reset-pairing` forgets it.
  A MAC is not a secret: this keeps neighbours' boards out, not a determined attacker.
- **Cost:** usage counts the time an xAI session is open (conservative) in
  `~/.config/potato-grok/usage.json`; at the cap the board shows 「今天的通话额度用完了」.
- **Network:** UDP broadcast discovery and one TCP stream, both on port 47823, LAN only.
  If the macOS firewall is on, allow incoming connections for Python.
- The terminal prints what you said and Grok's reply when the API sends transcripts.

### Grok Bot link (memory + tasks)

Optional. With it, every chat starts with a memory summary written by your Grok
Bot chief of staff, and Grok can hand a spoken task to that bot ("让幕僚长明天
十点提醒我…"); it answers 「已经交给幕僚长了」 and the bot reports back the
usual way. The link is one Grok Bot routine with a **Webhook** trigger.

1. In Grok Bot, ask the chief-of-staff bot in chat to set up a routine with a
   **Webhook** trigger and the routine instructions below. Open the routine
   (bot name in the chat header → Routines) and copy **POST to URL** (the
   whole `https://…` line) and **Secret**. Grok automations created on the
   web show an endpoint and a `whsec_…` signing secret instead; either works.
2. Store each in the login Keychain. Copy the value right before its command;
   the prompt asks twice and echoes nothing. `-U` replaces an earlier entry:

   ```sh
   security add-generic-password -U -s potato-grok -a grokbot-webhook-url -w
   security add-generic-password -U -s potato-grok -a grokbot-webhook-secret -w
   ```

3. The bridge reads them for every delivery, so no restart is needed. At
   start-up it says 「Grok Bot：可派任务给幕僚长」, or names the entry that is wrong.

The routine must be active: a paused one answers HTTP 400 and drops the call.
A `whsec_…` secret signs each delivery with the Standard Webhooks scheme
(HMAC-SHA256, `webhook-id` / `webhook-timestamp` / `webhook-signature`); any
other secret is sent as `Authorization: Bearer <secret>`, over https only. The
body is one of two JSON objects, both with `"source": "potato"` and `sent_at`:

- `{"kind": "task", "task": "<tidied task>", "heard": "<speech transcript>"}`:
  sent when Grok calls `dispatch_to_chief_of_staff`. Grok only says it was
  handed over, never that it is done.
- `{"kind": "memory_refresh", "write_to": "<path>", "max_chars": 3000}`: sent
  at start-up and when a chat opens, if the summary is missing or older than
  `--memory-max-age` hours (default 12), at most once per that period.

The summary file (`--memory-file`, default `~/.config/potato-grok/grokbot-memory.md`)
is read for every new Grok session, up to 6000 characters, and becomes part of
the xAI session prompt. Writing it needs the routine to reach this Mac; if your
bot cannot, have it write into a synced folder and point `--memory-file` there.
`GROKBOT_WEBHOOK_URL` / `GROKBOT_WEBHOOK_SECRET` override the Keychain;
`--no-grokbot` turns the link off.

Routine instructions (paste into the routine; adjust to taste):

```text
这个 routine 只接收 Paul 桌面设备 Potato 的语音桥接发来的 webhook。
先读 payload：source 不是 "potato" 的一律忽略。

kind = "memory_refresh"：
用你对 Paul 的长期记忆，写一份不超过 max_chars 字的中文要点摘要：他是谁、怎么称呼他、
说话和生活偏好、正在做的项目、重要的人、近期日程和待办。只写语音闲聊用得上、可以说出口的内容；
不要写密码、密钥、证件号、账户和金融信息、健康细节。用 Mac 上的工具把摘要（UTF-8 Markdown）
覆盖写入 write_to 指定的文件，不要写到别处。

kind = "task"：
这是 Paul 对着 Potato 说的话：task 是整理后的任务，heard 是语音识别的原话，有歧义时以 heard 为准。
像平时处理 Paul 交代的事一样去办。对外发消息、发帖、花钱、删除、改账户设置这类动作，
照例先在主聊天里请 Paul 确认，不要因为来自 Potato 就直接执行。听不清或缺信息时，在主聊天里问 Paul。
办完或需要确认时，用平时的方式告诉 Paul。
```

### Board protocol

Frames are `[type u8][length u16 LE][payload]` (see
`components/app_grok/private/grok_link.h`). Discovery: the board broadcasts
`POTATO-GROK/1 DISCOVER <mac>`; the bridge replies `POTATO-GROK/1 HERE <port>`.
The board sends 16 kHz mono PCM16; the bridge upsamples to 24 kHz for xAI and
returns 24 kHz mono PCM16 in frames of at most 100 ms. Every TALK/SEND/CANCEL,
answer frame and error carries the board's turn number, so audio from a
cancelled turn is dropped.

## passport_bridge.py — Mac data service for the token page

The token page shows how many tokens Claude Code and Codex used on this Mac. The
service sums the local logs (numbers only, no conversation text) and serves them
at `GET /v1/token` on port 47822. Standard library only:

```sh
python3 tools/passport_bridge.py --no-eventkit
```

`--no-eventkit` keeps it away from Calendar and Reminders, which this firmware
does not use. The same file can also serve weather, calendar and reminders to
other boards; one running copy per Mac is enough. There is no authentication, so
run it on a trusted LAN only.

The board finds the Mac through a UDP broadcast on port 47821 every 3 s. If the
page keeps saying 「请在 Mac 上开小服务」 while the service is running, the broadcast
is not reaching the board; send it a copy directly:

```sh
python3 tools/passport_bridge.py --no-eventkit --notify AA:BB:CC:DD:EE:FF@192.168.1.23
```

## hardware-hub/ (optional)

`mosaico.json` describes this board and its two services for
[Hardware Hub](https://github.com/paulzheng116/PaulZs-Hardware-Hub), a macOS menu
bar status panel. Copy it to `~/.config/hardware-hub/` and fill in the board's
MAC. Nothing here depends on it.

## quality/

Format rules, project policy and hook setup.
