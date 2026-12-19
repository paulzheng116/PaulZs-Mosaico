#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Mac bridge between the Potato "Grok" page and the xAI realtime voice API.

The board finds this bridge on the LAN (UDP broadcast), streams microphone audio
while the finger is down and plays the answer. The xAI API key stays on this
Mac: it is read from $XAI_API_KEY or the login Keychain and never sent to the
board. Python standard library only (3.9+).

    # once: store the key in the Keychain (the command prompts for it)
    security add-generic-password -s potato-grok -a xai -w
    python3 tools/grok_bridge.py              # talk to Grok
    python3 tools/grok_bridge.py --echo       # free test: plays back what you said

The first board that connects is paired (trust on first use); others are
refused until --reset-pairing. A daily cap (default 30 minutes of open xAI
session time) stops runaway costs. See tools/README.md.

Optional Grok Bot link: with a routine webhook stored in the Keychain, Grok can
hand a spoken task to the Grok Bot chief of staff, and each chat starts with
the memory summary that routine writes to --memory-file.
"""
from __future__ import annotations

import argparse
import asyncio
import base64
import datetime as dt
import hashlib
import hmac
import http.client
import json
import os
import ssl
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
from array import array
from pathlib import Path

PORT = 47823
PROTO = 1
DISCOVER = b"POTATO-GROK/1 DISCOVER"
HERE = "POTATO-GROK/1 HERE {port}"
XAI_URL = "wss://api.x.ai/v1/realtime?model={model}"
KEYCHAIN_SERVICE, KEYCHAIN_ACCOUNT = "potato-grok", "xai"
CONFIG_DIR = Path.home() / ".config" / "potato-grok"
DEFAULT_INSTRUCTIONS = (
    "你是住在桌面小设备里的 Grok，正在和主人语音聊天。用简短、口语化的中文回答，"
    "一般不超过三句话；主人用别的语言时就用同一种语言回答。"
)

# Grok Bot routine webhook (Standard Webhooks signing); URL and secret live in the Keychain.
GROKBOT_URL_ACCOUNT, GROKBOT_SECRET_ACCOUNT = "grokbot-webhook-url", "grokbot-webhook-secret"
GROKBOT_URL_ENV, GROKBOT_SECRET_ENV = "GROKBOT_WEBHOOK_URL", "GROKBOT_WEBHOOK_SECRET"
WEBHOOK_TIMEOUT_S = 8.0           # The board gives up after 15 s without an answer.
SIGNING_PREFIX, BEARER_PREFIX = "whsec_", "Bearer "
LOOPBACK_HOSTS = ("127.0.0.1", "localhost", "::1")   # Only these may use plain http (tests).
HTTP_HINTS = {400: "routine 可能被暂停了", 401: "密钥不对", 403: "密钥不对", 404: "地址不对"}
MEMORY_FILE = CONFIG_DIR / "grokbot-memory.md"
MEMORY_MAX_CHARS = 6000           # Prompt budget for the memory summary.
MEMORY_ASK_CHARS = 3000           # Length asked of the routine.
DISPATCH_TOOL = "dispatch_to_chief_of_staff"
DISPATCH_TOOL_SPEC = {
    "type": "function",
    "name": DISPATCH_TOOL,
    "description": (
        "把主人交代的事交给主人的 Grok Bot 幕僚长（chief of staff）去办，比如安排日程、提醒、"
        "查资料、写东西、跟进项目、找人。只在主人明确要你交给幕僚长 / chief of staff / grokbot，"
        "或明确要你去办一件需要动手的事时调用；闲聊和你能直接回答的问题不要调用。"),
    "parameters": {
        "type": "object",
        "properties": {
            "task": {
                "type": "string",
                "description": "尽量保留主人原话，整理成一条清楚、可执行的中文任务，写明时间、对象等细节。",
            },
        },
        "required": ["task"],
    },
}
DISPATCH_HINT = (
    "你可以用 dispatch_to_chief_of_staff 把主人交代的事交给他的 Grok Bot 幕僚长。"
    "调用前不用再确认；结果是 sent 就简短告诉主人已经交代了，结果会由幕僚长另行回复；"
    "是 failed 就如实说没发出去。不要假装事情已经办完。"
)
MEMORY_HEADER = "以下是主人的 Grok Bot 幕僚长整理的、关于主人的记忆摘要（{age}）。自然地用上，不要逐条复述：\n"

# Device frames: [type u8][length u16 LE][payload].
HELLO, AUDIO_UP, TALK, SEND, CANCEL, PING = 0x01, 0x02, 0x03, 0x04, 0x05, 0x06
READY, AUDIO_DOWN, TURN_END, ERROR, PONG = 0x81, 0x82, 0x83, 0x84, 0x86
ERR_FAILED, ERR_NO_KEY, ERR_QUOTA, ERR_NOT_PAIRED = 1, 2, 3, 4

DEVICE_RATE, GROK_RATE = 16000, 24000
USAGE_FLUSH_S = 10.0
DOWN_CHUNK = GROK_RATE * 2 // 10       # 100 ms of 24 kHz PCM16 per frame.
CONNECT_TIMEOUT_S = 10.0


def log(message: str) -> None:
    print(time.strftime("%H:%M:%S"), message, flush=True)


# ---- Settings kept on this Mac ---------------------------------------------

class Store:
    """Pairing and daily usage in ~/.config/potato-grok (never the API key)."""

    def __init__(self, directory: Path):
        self.dir = directory
        self.pairing = directory / "pairing.json"
        self.usage = directory / "usage.json"

    def _read(self, path: Path) -> dict:
        try:
            return json.loads(path.read_text())
        except (OSError, ValueError):
            return {}

    def _write(self, path: Path, data: dict) -> None:
        self.dir.mkdir(parents=True, exist_ok=True)
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(data))
        tmp.replace(path)

    def paired_mac(self) -> str | None:
        return self._read(self.pairing).get("mac")

    def pair(self, mac: str) -> None:
        self._write(self.pairing, {"mac": mac, "since": dt.datetime.now().isoformat(timespec="seconds")})

    def reset_pairing(self) -> None:
        self.pairing.unlink(missing_ok=True)

    def used_seconds(self) -> float:
        data = self._read(self.usage)
        return float(data.get("seconds", 0.0)) if data.get("date") == dt.date.today().isoformat() else 0.0

    def add_seconds(self, seconds: float) -> None:
        self._write(self.usage, {"date": dt.date.today().isoformat(), "seconds": self.used_seconds() + seconds})


def load_secret(account: str, env: str) -> str | None:
    """The environment variable wins; otherwise the login Keychain item potato-grok/<account>."""
    value = os.environ.get(env, "").strip()
    if value:
        return value
    try:
        out = subprocess.run(
            ["security", "find-generic-password", "-s", KEYCHAIN_SERVICE, "-a", account, "-w"],
            capture_output=True, text=True, timeout=10, check=False)
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() or None


def load_api_key() -> str | None:
    return load_secret(KEYCHAIN_ACCOUNT, "XAI_API_KEY")


# ---- Grok Bot (routine webhook + memory summary) ----------------------------

class GrokBot:
    """Sends signed deliveries to one Grok Bot routine and reads the memory summary
    that routine writes back. Credentials are re-read per delivery, so they can be
    added or rotated without restarting, and are never logged."""

    def __init__(self, memory_file: Path, memory_max_age_h: float, enabled: bool):
        self.memory_file = memory_file
        self.memory_max_age_s = memory_max_age_h * 3600.0
        self.enabled = enabled
        self.refresh_asked = 0.0      # time.time() of the last memory_refresh delivery.

    def credentials(self) -> tuple[str, str] | None:
        if not self.enabled:
            return None
        url = load_secret(GROKBOT_URL_ACCOUNT, GROKBOT_URL_ENV)
        secret = load_secret(GROKBOT_SECRET_ACCOUNT, GROKBOT_SECRET_ENV)
        return (url, secret) if url and secret else None

    @staticmethod
    def problem(url: str, secret: str) -> str | None:
        """Why this endpoint / secret pair cannot work, without echoing either."""
        parts = urllib.parse.urlsplit(url)
        loopback = parts.scheme == "http" and parts.hostname in LOOPBACK_HOSTS
        if not parts.netloc or not (parts.scheme == "https" or loopback):
            return "webhook 地址不对（应是 https:// 开头的整条地址）"
        if secret.startswith(SIGNING_PREFIX):
            try:
                base64.b64decode(secret.removeprefix(SIGNING_PREFIX), validate=True)
            except ValueError:
                return "签名密钥格式不对（whsec_ 后面应是 base64）"
        elif len(GrokBot.authorization(secret).split()) != 2:
            return "密钥格式不对（里面有多余的空格或换行）"
        return None

    @staticmethod
    def authorization(secret: str) -> str:
        """Authorization value for a non-whsec_ secret: a bare key becomes a Bearer
        token; a copied header ("Bearer …", optionally "Authorization: …") is kept."""
        value = secret.strip()
        if value.lower().startswith("authorization:"):
            value = value.split(":", 1)[1].strip()
        return value if " " in value else BEARER_PREFIX + value

    @staticmethod
    def headers(secret: str, body: bytes) -> dict[str, str]:
        """whsec_ secrets sign the body (Standard Webhooks, docs.x.ai automations);
        other keys, such as a Grok Bot routine's Secret, go as a Bearer token."""
        headers = {"content-type": "application/json"}
        if not secret.startswith(SIGNING_PREFIX):
            headers["authorization"] = GrokBot.authorization(secret)
            return headers
        webhook_id = f"msg_{uuid.uuid4().hex}"
        timestamp = str(int(time.time()))
        key = base64.b64decode(secret.removeprefix(SIGNING_PREFIX), validate=True)
        digest = hmac.new(key, f"{webhook_id}.{timestamp}.".encode() + body, hashlib.sha256).digest()
        headers.update({
            "webhook-id": webhook_id,
            "webhook-timestamp": timestamp,
            "webhook-signature": "v1," + base64.b64encode(digest).decode(),
        })
        return headers

    @staticmethod
    def _deliver(url: str, secret: str, payload: dict) -> tuple[bool, str]:
        problem = GrokBot.problem(url, secret)
        if problem:
            return False, problem
        body = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode()
        request = urllib.request.Request(url, data=body, method="POST", headers=GrokBot.headers(secret, body))
        try:
            with urllib.request.urlopen(request, timeout=WEBHOOK_TIMEOUT_S) as response:
                status = response.status
        except urllib.error.HTTPError as exc:
            status = exc.code
        except (urllib.error.URLError, OSError) as exc:
            return False, f"网络错误：{getattr(exc, 'reason', exc)}"
        except ValueError:            # Its message would quote the endpoint.
            return False, "webhook 地址不对"
        if 200 <= status < 300:
            return True, str(status)
        hint = HTTP_HINTS.get(status)
        return False, f"HTTP {status}" + (f"（{hint}）" if hint else "")

    async def send(self, payload: dict) -> tuple[bool, str]:
        creds = await asyncio.to_thread(self.credentials)
        if not creds:
            return False, "没有配置 Grok Bot webhook"
        payload = {"source": "potato", "sent_at": dt.datetime.now().astimezone().isoformat(timespec="seconds"),
                   **payload}
        return await asyncio.to_thread(self._deliver, *creds, payload)

    def memory(self) -> tuple[str, float] | None:
        """(summary, age in seconds), or None without a summary."""
        try:
            text = self.memory_file.read_text(encoding="utf-8").strip()
            age = time.time() - self.memory_file.stat().st_mtime
        except (OSError, UnicodeDecodeError):
            return None
        return (text[:MEMORY_MAX_CHARS], age) if text else None

    async def refresh_memory_if_stale(self) -> None:
        current = self.memory()
        if current and current[1] < self.memory_max_age_s:
            return
        if time.time() - self.refresh_asked < self.memory_max_age_s:
            return                    # Asked already; the routine may still be writing.
        if not await asyncio.to_thread(self.credentials):
            return
        self.refresh_asked = time.time()
        ok, detail = await self.send({"kind": "memory_refresh", "write_to": str(self.memory_file),
                                      "max_chars": MEMORY_ASK_CHARS})
        if not ok:
            self.refresh_asked = 0.0  # Retry when the next chat opens.
        log(f"已请幕僚长更新记忆摘要（{detail}）" if ok else f"请幕僚长更新记忆摘要失败：{detail}")


def describe_age(seconds: float) -> str:
    if seconds < 3600:
        return f"{max(1, int(seconds // 60))} 分钟前更新"
    if seconds < 86400:
        return f"{int(seconds // 3600)} 小时前更新"
    return f"{int(seconds // 86400)} 天前更新"


# ---- Audio -----------------------------------------------------------------

def pcm_array(data: bytes) -> array:
    samples = array("h")
    samples.frombytes(data[: len(data) // 2 * 2])
    if sys.byteorder != "little":
        samples.byteswap()
    return samples


def pcm_bytes(samples: array) -> bytes:
    if sys.byteorder != "little":
        samples = array("h", samples)
        samples.byteswap()
    return samples.tobytes()


class Upsampler:
    """16 kHz -> 24 kHz linear interpolation, continuous across chunks."""

    def __init__(self):
        self.prev = 0
        self.pos3 = 3          # Next output position in thirds of an input sample.

    def process(self, pcm: bytes) -> bytes:
        src = pcm_array(pcm)
        if not src:
            return b""
        samples = [self.prev, *src]
        out = array("h")
        limit = (len(samples) - 1) * 3
        pos3 = self.pos3
        while pos3 < limit:
            i, frac = divmod(pos3, 3)
            a, b = samples[i], samples[i + 1]
            out.append(a + (b - a) * frac // 3)
            pos3 += 2          # 16 kHz to 24 kHz is 2 input steps per 3 outputs.
        self.pos3 = pos3 - limit
        self.prev = samples[-1]
        return pcm_bytes(out)


# ---- Minimal WebSocket client (RFC 6455) -----------------------------------

class WebSocketError(Exception):
    pass


class WebSocket:
    GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

    def __init__(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter):
        self.reader, self.writer = reader, writer
        self.lock = asyncio.Lock()
        self.closed = False

    @staticmethod
    def _ssl_context() -> ssl.SSLContext:
        ctx = ssl.create_default_context()
        if not ctx.cert_store_stats().get("x509_ca") and Path("/etc/ssl/cert.pem").exists():
            ctx.load_verify_locations("/etc/ssl/cert.pem")   # macOS system roots.
        return ctx

    @staticmethod
    def _route(host: str, port: int) -> dict:
        # Match urllib's macOS HTTPS routing. TLS still terminates at xAI.
        proxy = urllib.request.getproxies().get("https")
        if not proxy or urllib.request.proxy_bypass(host):
            return {"host": host, "port": port}
        endpoint = urllib.parse.urlsplit(proxy if "://" in proxy else "http://" + proxy)
        if endpoint.scheme != "http" or not endpoint.hostname:
            raise WebSocketError("语音连接需要 HTTP CONNECT 代理")
        tunnel = http.client.HTTPConnection(endpoint.hostname, endpoint.port or 80,
                                            timeout=CONNECT_TIMEOUT_S)
        try:
            tunnel.set_tunnel(host, port)
            tunnel.connect()
            return {"sock": tunnel.sock.dup()}
        except http.client.HTTPException as exc:
            raise WebSocketError("代理连接失败") from exc
        finally:
            tunnel.close()

    @classmethod
    async def connect(cls, url: str, headers: dict) -> "WebSocket":
        parts = urllib.parse.urlsplit(url)
        host, port = parts.hostname, parts.port or 443
        async def open_stream():
            route = await asyncio.to_thread(cls._route, host, port)
            return await asyncio.open_connection(**route, ssl=cls._ssl_context(), server_hostname=host)

        reader, writer = await asyncio.wait_for(open_stream(), CONNECT_TIMEOUT_S)
        key = base64.b64encode(os.urandom(16)).decode()
        target = parts.path + (f"?{parts.query}" if parts.query else "")
        lines = [f"GET {target} HTTP/1.1", f"Host: {host}", "Upgrade: websocket", "Connection: Upgrade",
                 f"Sec-WebSocket-Key: {key}", "Sec-WebSocket-Version: 13"]
        lines += [f"{name}: {value}" for name, value in headers.items()]
        writer.write(("\r\n".join(lines) + "\r\n\r\n").encode())
        await writer.drain()
        head = (await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), CONNECT_TIMEOUT_S)).decode("latin-1")
        status, *fields = head.split("\r\n")
        found = {}
        for field in fields:
            name, _, value = field.partition(":")
            found[name.strip().lower()] = value.strip()
        if " 101 " not in f"{status} ":
            body = b""
            length = int(found.get("content-length", "0") or 0)
            if length:
                body = await asyncio.wait_for(reader.readexactly(min(length, 2048)), CONNECT_TIMEOUT_S)
            writer.close()
            raise WebSocketError(f"{status.strip()} {body.decode('utf-8', 'replace')[:300]}")
        accept = base64.b64encode(hashlib.sha1(key.encode() + cls.GUID).digest()).decode()
        if found.get("sec-websocket-accept") != accept:
            writer.close()
            raise WebSocketError("bad Sec-WebSocket-Accept")
        return cls(reader, writer)

    async def _send(self, opcode: int, payload: bytes) -> None:
        n = len(payload)
        head = bytearray([0x80 | opcode])
        if n < 126:
            head.append(0x80 | n)
        elif n < 65536:
            head.append(0x80 | 126)
            head += n.to_bytes(2, "big")
        else:
            head.append(0x80 | 127)
            head += n.to_bytes(8, "big")
        mask = os.urandom(4)
        head += mask
        if n:
            keystream = (mask * (n // 4 + 1))[:n]
            payload = (int.from_bytes(payload, "big") ^ int.from_bytes(keystream, "big")).to_bytes(n, "big")
        async with self.lock:
            self.writer.write(bytes(head) + payload)
            await self.writer.drain()

    async def send_json(self, message: dict) -> None:
        await self._send(0x1, json.dumps(message, ensure_ascii=False).encode())

    async def recv(self):
        """Next text (str) or binary (bytes) message; None once closed."""
        parts, kind = [], None
        while True:
            try:
                b1, b2 = await self.reader.readexactly(2)
                n = b2 & 0x7F
                if n == 126:
                    n = int.from_bytes(await self.reader.readexactly(2), "big")
                elif n == 127:
                    n = int.from_bytes(await self.reader.readexactly(8), "big")
                mask = await self.reader.readexactly(4) if b2 & 0x80 else None
                data = await self.reader.readexactly(n) if n else b""
            except (asyncio.IncompleteReadError, ConnectionError, OSError):
                self.closed = True
                return None
            if mask:
                data = bytes(byte ^ mask[i & 3] for i, byte in enumerate(data))
            opcode = b1 & 0x0F
            if opcode == 0x8:
                self.closed = True
                try:
                    await self._send(0x8, data[:2])
                except (ConnectionError, OSError):
                    pass
                return None
            if opcode == 0x9:
                await self._send(0xA, data)
                continue
            if opcode == 0xA:
                continue
            if opcode in (0x1, 0x2):
                kind, parts = opcode, [data]
            elif opcode == 0x0:
                parts.append(data)
            if b1 & 0x80 and kind:
                payload = b"".join(parts)
                return payload.decode("utf-8", "replace") if kind == 0x1 else payload

    async def close(self) -> None:
        if not self.closed:
            self.closed = True
            try:
                await self._send(0x8, struct.pack(">H", 1000))
            except (ConnectionError, OSError):
                pass
        self.writer.close()


# ---- Bridge ----------------------------------------------------------------

class Bridge:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.store = Store(args.config_dir)
        self.device: DeviceLink | None = None
        self.ws: WebSocket | None = None
        self.ws_since = 0.0
        self.reader_task: asyncio.Task | None = None
        self.last_activity = time.monotonic()
        self.listen_turn = 0           # Turn whose audio we forward to Grok.
        self.pending_turn = 0          # Sent; waiting for response.created.
        self.responses: dict[str, int] = {}
        self.answer_turn = 0           # Turn whose answer is streaming.
        self.upsampler = Upsampler()
        self.heard: list[bytes] = []   # --echo: the user's audio for this turn.
        self.transcript: list[str] = []
        self.grokbot = GrokBot(args.memory_file, args.memory_max_age, not args.no_grokbot)
        self.calls: list[dict] = []    # Function calls of the answer being streamed.
        self.tool_turn = 0             # Turn whose function calls are running.
        self.heard_text = ""           # Transcript of the user's latest turn.
        self.background: set[asyncio.Task] = set()

    # -- usage --

    def minutes_used(self) -> float:
        live = time.monotonic() - self.ws_since if self.ws else 0.0
        return (self.store.used_seconds() + live) / 60.0

    # -- xAI session --

    async def session_extras(self) -> tuple[str, list[dict], str]:
        """Instructions, tools and a log note for the Grok Bot link, read per session."""
        instructions, tools, notes = self.args.instructions, [], []
        memory = self.grokbot.memory()
        if memory:
            text, age = memory
            instructions += "\n\n" + MEMORY_HEADER.format(age=describe_age(age)) + text
            notes.append(f"带上记忆摘要（{describe_age(age)}）")
        if await asyncio.to_thread(self.grokbot.credentials):
            instructions += "\n\n" + DISPATCH_HINT
            tools.append(DISPATCH_TOOL_SPEC)
            notes.append("可派任务给幕僚长")
        return instructions, tools, "，".join(notes)

    async def open_grok(self) -> WebSocket:
        if self.ws and not self.ws.closed:
            return self.ws
        key = load_api_key()
        if not key:
            raise PermissionError("no key")
        url = XAI_URL.format(model=urllib.parse.quote(self.args.model))
        ws = await WebSocket.connect(url, {"Authorization": f"Bearer {key}"})
        del key
        instructions, tools, note = await self.session_extras()
        session = {
            "voice": self.args.voice,
            "instructions": instructions,
            "turn_detection": None,
            "audio": {
                "input": {"format": {"type": "audio/pcm", "rate": GROK_RATE}},
                "output": {"format": {"type": "audio/pcm", "rate": GROK_RATE}},
            },
        }
        if tools:
            session["tools"] = tools
        await ws.send_json({"type": "session.update", "session": session})
        self.ws, self.ws_since = ws, time.monotonic()
        self.reader_task = asyncio.create_task(self.read_grok(ws))
        log(f"已连上 Grok（{self.args.model}，声音 {self.args.voice}）" + (f" · {note}" if note else ""))
        self.spawn(self.grokbot.refresh_memory_if_stale())
        return ws

    def spawn(self, coro) -> None:
        """Fire-and-forget task kept referenced until it finishes."""
        task = asyncio.create_task(coro)
        self.background.add(task)
        task.add_done_callback(self.background.discard)

    async def close_grok(self, reason: str) -> None:
        ws, self.ws = self.ws, None
        if not ws:
            return
        self.store.add_seconds(time.monotonic() - self.ws_since)
        self.ws_since = time.monotonic()
        await ws.close()
        log(f"Grok 会话已关闭（{reason}）· 今日已用 {self.minutes_used():.1f}/{self.args.daily_minutes} 分钟")

    async def idle_watch(self) -> None:
        while True:
            await asyncio.sleep(1.0)
            if self.ws and time.monotonic() - self.ws_since >= USAGE_FLUSH_S:
                # Keep usage.json current, so a restart or a monitor sees today's minutes.
                now = time.monotonic()
                self.store.add_seconds(now - self.ws_since)
                self.ws_since = now
            busy = self.listen_turn or self.pending_turn or self.answer_turn or self.tool_turn
            if self.ws and not busy and time.monotonic() - self.last_activity > self.args.idle:
                await self.close_grok("空闲")

    async def read_grok(self, ws: WebSocket) -> None:
        while True:
            message = await ws.recv()
            if message is None:
                break
            if isinstance(message, str):
                try:
                    await self.on_grok_event(json.loads(message))
                except ValueError:
                    continue
        if self.ws is ws:
            self.store.add_seconds(time.monotonic() - self.ws_since)
            self.ws = None
            log("Grok 断开了连接")
        turn = self.answer_turn or self.pending_turn or self.tool_turn
        if turn:
            self.answer_turn = self.pending_turn = self.tool_turn = 0
            await self.to_device(ERROR, bytes([turn, ERR_FAILED]))

    async def on_grok_event(self, event: dict) -> None:
        kind = event.get("type", "")
        if kind != "ping":   # xAI pings every 10 s; that is not conversation activity.
            self.last_activity = time.monotonic()
        if kind == "response.created":
            rid = (event.get("response") or {}).get("id")
            if self.pending_turn:
                if rid:
                    self.responses[rid] = self.pending_turn
                self.answer_turn, self.pending_turn = self.pending_turn, 0
                self.transcript = []
                self.calls = []
        elif kind in ("response.output_audio.delta", "response.audio.delta"):
            turn = self.turn_of(event.get("response_id"))
            if turn:
                pcm = base64.b64decode(event.get("delta", ""))
                for at in range(0, len(pcm), DOWN_CHUNK):
                    await self.to_device(AUDIO_DOWN, bytes([turn]) + pcm[at:at + DOWN_CHUNK])
        elif kind in ("response.output_audio_transcript.delta", "response.audio_transcript.delta"):
            if self.turn_of(event.get("response_id")):
                self.transcript.append(event.get("delta", ""))
        elif kind == "conversation.item.input_audio_transcription.completed":
            text = (event.get("transcript") or "").strip()
            if text:
                self.heard_text = text
                log(f"🗣  你：{text}")
        elif kind == "response.function_call_arguments.done":
            if self.turn_of(event.get("response_id")):
                self.calls.append({"name": event.get("name", ""), "call_id": event.get("call_id", ""),
                                   "arguments": event.get("arguments") or "{}"})
        elif kind == "response.done":
            response = event.get("response") or {}
            turn = self.responses.pop(response.get("id"), 0) if response.get("id") else self.answer_turn
            if turn and turn == self.answer_turn:
                self.answer_turn = 0
                if self.transcript:
                    log(f"🤖 Grok：{''.join(self.transcript).strip()}")
                calls, self.calls = self.calls, []
                if calls and response.get("status") == "completed":
                    await self.run_calls(turn, calls)   # The spoken answer follows on the same turn.
                    return
                if response.get("status") == "failed":
                    log(f"Grok 回答失败：{json.dumps(response.get('status_details'), ensure_ascii=False)}")
                    await self.to_device(ERROR, bytes([turn, ERR_FAILED]))
                else:
                    await self.to_device(TURN_END, bytes([turn]))
                log(f"今日已用 {self.minutes_used():.1f}/{self.args.daily_minutes} 分钟")
        elif kind == "error":
            err = event.get("error") or {}
            text = f"{err.get('code', '')} {err.get('message', '')}".strip()
            if "cancel" in text.lower():
                return   # Cancelling an answer that already ended.
            log(f"Grok 报错：{text}")
            turn = self.answer_turn or self.pending_turn
            if turn:
                self.answer_turn = self.pending_turn = 0
                await self.to_device(ERROR, bytes([turn, ERR_FAILED]))

    async def run_calls(self, turn: int, calls: list[dict]) -> None:
        """Run the answer's function calls, return their outputs, then ask Grok to go on
        speaking for the same device turn. A new talk or a cancel meanwhile drops the reply."""
        ws = self.ws
        self.tool_turn = turn
        outputs = [(call["call_id"], await self.run_call(call)) for call in calls]
        if not ws or ws.closed or self.ws is not ws:
            return
        for call_id, result in outputs:
            await ws.send_json({"type": "conversation.item.create", "item": {
                "type": "function_call_output", "call_id": call_id,
                "output": json.dumps(result, ensure_ascii=False)}})
        if self.tool_turn != turn:
            return
        self.tool_turn, self.pending_turn = 0, turn
        await ws.send_json({"type": "response.create"})

    async def run_call(self, call: dict) -> dict:
        if call["name"] != DISPATCH_TOOL:
            return {"status": "failed", "reason": f"未知函数 {call['name']}"}
        try:
            task = str(json.loads(call["arguments"]).get("task", "")).strip()
        except (ValueError, AttributeError):
            task = ""
        if not task:
            return {"status": "failed", "reason": "任务是空的"}
        ok, detail = await self.grokbot.send({"kind": "task", "task": task, "heard": self.heard_text})
        log(f"📮 交给幕僚长：{task}（{detail}）" if ok else f"📮 没交出去：{task}（{detail}）")
        return {"status": "sent"} if ok else {"status": "failed", "reason": detail}

    def turn_of(self, response_id: str | None) -> int:
        turn = self.responses.get(response_id, 0) if response_id else self.answer_turn
        return turn if turn and turn == self.answer_turn else 0

    # -- device --

    async def to_device(self, frame: int, payload: bytes = b"") -> None:
        if self.device:
            await self.device.send(frame, payload)

    async def on_talk(self, turn: int) -> None:
        self.last_activity = time.monotonic()
        if self.answer_turn or self.pending_turn or self.tool_turn:
            await self.cancel_answer()
        self.upsampler = Upsampler()
        self.heard = []
        self.heard_text = ""
        if self.args.echo:
            self.listen_turn = turn
            return
        if self.minutes_used() >= self.args.daily_minutes:
            log(f"今日额度 {self.args.daily_minutes} 分钟已用完（--daily-minutes 可调）")
            await self.to_device(ERROR, bytes([turn, ERR_QUOTA]))
            return
        try:
            ws = await self.open_grok()
            await ws.send_json({"type": "input_audio_buffer.clear"})
        except PermissionError:
            log("没有找到 xAI 密钥：运行 security add-generic-password -s potato-grok -a xai -w 添加")
            await self.to_device(ERROR, bytes([turn, ERR_NO_KEY]))
            return
        except (OSError, asyncio.TimeoutError, WebSocketError) as exc:
            log(f"连不上 Grok：{exc or type(exc).__name__}")
            await self.to_device(ERROR, bytes([turn, ERR_FAILED]))
            return
        self.listen_turn = turn

    async def on_audio(self, pcm: bytes) -> None:
        if not self.listen_turn:
            return
        if self.args.echo:
            self.heard.append(pcm)
            return
        audio = self.upsampler.process(pcm)
        if audio and self.ws:
            await self.ws.send_json({"type": "input_audio_buffer.append",
                                     "audio": base64.b64encode(audio).decode()})

    async def on_send(self, turn: int) -> None:
        self.last_activity = time.monotonic()
        if turn != self.listen_turn:
            return
        self.listen_turn = 0
        if self.args.echo:
            await self.echo(turn)
            return
        if not self.ws:
            await self.to_device(ERROR, bytes([turn, ERR_FAILED]))
            return
        self.pending_turn = turn
        await self.ws.send_json({"type": "input_audio_buffer.commit"})
        await self.ws.send_json({"type": "response.create"})

    async def on_cancel(self, turn: int) -> None:
        if turn == self.listen_turn:
            self.listen_turn = 0
            if self.ws:
                await self.ws.send_json({"type": "input_audio_buffer.clear"})
        if turn in (self.answer_turn, self.pending_turn, self.tool_turn):
            await self.cancel_answer()

    async def cancel_answer(self) -> None:
        self.answer_turn = self.pending_turn = self.tool_turn = 0
        self.calls = []
        if self.ws:
            await self.ws.send_json({"type": "response.cancel"})
            log("（打断了 Grok）")

    async def echo(self, turn: int) -> None:
        """--echo: play the user's own audio back, as if it were the answer."""
        up = Upsampler()
        pcm = b"".join(up.process(chunk) for chunk in self.heard)
        self.heard = []
        log(f"回放 {len(pcm) / (GROK_RATE * 2):.1f} 秒录音")
        await asyncio.sleep(0.6)
        for at in range(0, len(pcm), DOWN_CHUNK):
            await self.to_device(AUDIO_DOWN, bytes([turn]) + pcm[at:at + DOWN_CHUNK])
        await self.to_device(TURN_END, bytes([turn]))

    async def device_gone(self, link: "DeviceLink") -> None:
        if self.device is link:
            self.device = None
            self.listen_turn = 0
            if self.answer_turn or self.pending_turn or self.tool_turn:
                await self.cancel_answer()


class DeviceLink:
    def __init__(self, bridge: Bridge, reader: asyncio.StreamReader, writer: asyncio.StreamWriter):
        self.bridge, self.reader, self.writer = bridge, reader, writer
        self.peer = writer.get_extra_info("peername")

    async def send(self, frame: int, payload: bytes = b"") -> None:
        try:
            self.writer.write(struct.pack("<BH", frame, len(payload)) + payload)
            await self.writer.drain()
        except (ConnectionError, OSError):
            pass

    async def frame(self):
        frame, length = struct.unpack("<BH", await self.reader.readexactly(3))
        return frame, await self.reader.readexactly(length) if length else b""

    async def run(self) -> None:
        bridge = self.bridge
        try:
            frame, payload = await asyncio.wait_for(self.frame(), 5.0)
            if frame != HELLO:
                return
            hello = json.loads(payload.decode("utf-8", "replace"))
            mac = str(hello.get("mac", "")).lower()
            paired = bridge.store.paired_mac()
            if not paired:
                bridge.store.pair(mac)
                log(f"已绑定这台 Potato：{mac}（换设备用 --reset-pairing）")
            elif paired != mac:
                log(f"拒绝了未绑定的设备 {mac}（{self.peer[0]}）")
                await self.send(ERROR, bytes([0, ERR_NOT_PAIRED]))
                return
            if bridge.device:
                bridge.device.writer.close()
            bridge.device = self
            await self.send(READY, json.dumps({"bridge": "potato-grok", "proto": PROTO}).encode())
            log(f"Potato 已连接（{self.peer[0]}）")
            while True:
                frame, payload = await self.frame()
                turn = payload[0] if payload else 0
                if frame == AUDIO_UP:
                    await bridge.on_audio(payload)
                elif frame == TALK:
                    await bridge.on_talk(turn)
                elif frame == SEND:
                    await bridge.on_send(turn)
                elif frame == CANCEL:
                    await bridge.on_cancel(turn)
                elif frame == PING:
                    await self.send(PONG)
        except (asyncio.IncompleteReadError, asyncio.TimeoutError, ConnectionError, OSError, ValueError):
            pass
        finally:
            if bridge.device is self:
                log("Potato 断开了")
            await bridge.device_gone(self)
            self.writer.close()


class Discovery(asyncio.DatagramProtocol):
    def __init__(self, port: int):
        self.port = port
        self.transport = None

    def connection_made(self, transport) -> None:
        self.transport = transport

    def datagram_received(self, data: bytes, addr) -> None:
        if data.startswith(DISCOVER):
            self.transport.sendto(HERE.format(port=self.port).encode(), addr)


async def serve(args: argparse.Namespace) -> None:
    bridge = Bridge(args)
    loop = asyncio.get_running_loop()
    await loop.create_datagram_endpoint(lambda: Discovery(args.port), local_addr=("0.0.0.0", args.port))
    server = await asyncio.start_server(lambda r, w: DeviceLink(bridge, r, w).run(), "0.0.0.0", args.port)
    mode = "回放测试（不连 Grok，不花钱）" if args.echo else f"Grok 语音（{args.model}）"
    log(f"桥接已启动：端口 {args.port} · {mode}")
    if not args.echo and not load_api_key():
        log("还没有 xAI 密钥：运行 security add-generic-password -s potato-grok -a xai -w 添加")
    paired = bridge.store.paired_mac()
    log(f"绑定设备：{paired}" if paired else "还没绑定设备：第一台连上的 Potato 会被绑定")
    if not args.echo and not args.no_grokbot:
        creds = bridge.grokbot.credentials()
        problem = creds and GrokBot.problem(*creds)
        if problem:
            log(f"Grok Bot：{problem}；改好钥匙串条目即可，不用重启")
        elif creds:
            memory = bridge.grokbot.memory()
            log("Grok Bot：可派任务给幕僚长 · " +
                (f"记忆摘要{describe_age(memory[1])}" if memory else "还没有记忆摘要，已请幕僚长写一份"))
            bridge.spawn(bridge.grokbot.refresh_memory_if_stale())
        else:
            log("Grok Bot：未配置 webhook（见 tools/README.md 的 Grok Bot link 一节），只能聊天")
    log("在 Potato 上打开 Grok 页面即可；Ctrl+C 退出")
    watcher = asyncio.create_task(bridge.idle_watch())
    try:
        async with server:
            await server.serve_forever()
    finally:
        watcher.cancel()
        await bridge.close_grok("退出")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--voice", default="eve", help="Grok voice (default eve)")
    parser.add_argument("--instructions", default=DEFAULT_INSTRUCTIONS, help="system prompt")
    parser.add_argument("--model", default="grok-voice-latest", help="realtime model")
    parser.add_argument("--daily-minutes", type=float, default=30.0,
                        help="cap on open xAI session minutes per day (default 30)")
    parser.add_argument("--idle", type=float, default=20.0,
                        help="close the xAI session after this many idle seconds (default 20)")
    parser.add_argument("--port", type=int, default=PORT, help=f"UDP/TCP port (default {PORT})")
    parser.add_argument("--echo", action="store_true", help="play back what was said; no xAI, no cost")
    parser.add_argument("--reset-pairing", action="store_true", help="forget the paired Potato and exit")
    parser.add_argument("--config-dir", type=Path, default=CONFIG_DIR, help=f"pairing and usage (default {CONFIG_DIR})")
    parser.add_argument("--memory-file", type=Path, default=MEMORY_FILE,
                        help=f"memory summary the Grok Bot routine writes (default {MEMORY_FILE})")
    parser.add_argument("--memory-max-age", type=float, default=12.0,
                        help="hours before the memory summary is refreshed (default 12)")
    parser.add_argument("--no-grokbot", action="store_true", help="no Grok Bot tasks or memory")
    args = parser.parse_args()
    if args.reset_pairing:
        Store(args.config_dir).reset_pairing()
        print("已清除绑定；下一台连上的 Potato 会被绑定。")
        return
    try:
        asyncio.run(serve(args))
    except KeyboardInterrupt:
        print()


if __name__ == "__main__":
    main()
