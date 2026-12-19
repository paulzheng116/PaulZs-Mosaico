#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Render the launcher's glyph atlases and the Potato tile icon.

Run by hand after changing on-screen text (outputs are committed, so builds do
not need the font):

    python assets_src/make_ui_glyphs.py [--font PATH]

Only characters that appear in the UI sources are rendered, per size:
  s  24 px  every literal outside the menus + meal names
  m  36 px  dish names, weather text, tile labels and statuses
  l  64 px  digits for timers / counters (tabular) and '.'
  x  136 px clock digits (tabular, opaque on black)
Outputs: assets_src/ui_font_*.{png,json}, ui_icon.{png,json} and
components/app_game_runtime/private/ui_glyphs.h.
"""
import argparse
import json
import math
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
HEADER = PROJECT / "components/app_game_runtime/private/ui_glyphs.h"
LAUNCHER = PROJECT / "components/app_launcher"
RUNTIME = PROJECT / "components/app_game_runtime"
FONT_CANDIDATES = [
    Path.home() / "Library/Mobile Documents/com~apple~CloudDocs/Design/Design-Share/"
    "Pauls Font.rightfontlibrary/fonts/N/Noto Sans CJK SC Medium/NotoSansCJKsc-Medium.otf",
    Path.home() / "DEV/Hardware/ai-passport/managed_components/lvgl__lvgl/scripts/built_in_font/"
    "SourceHanSansSC-Normal.otf",
]
DIGITS = "0123456789"
# M-size strings that live outside app_eat.c / app_weather.c (keep in sync with
# app_ui_view.c: tile labels and weather status lines).
M_EXTRA = ["Potato", "时钟", "番茄钟", "敲木鱼", "吃什么", "摇骰子", "节奏鼓垫", "舒尔特方格",
            "计时器", "Grok", "未配置 Wi-Fi", "正在联网…", "暂无天气", "合计", "？", " °-",
            "喝水提醒", "Token 用量", "打地鼠", "倾斜迷宫", "该喝水啦", " / 杯", "万亿"]
CJK_BASELINE = 0.88          # Ideographs span about -0.12..0.88 em.
COLUMNS = 16
PACK_PAD = 2                 # pack_game_assets.py centres smooth cells with 2 px.
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
MEAL = re.compile(r'\{"([^"]+)", \d+,')


def literals(path: Path) -> set[str]:
    chars: set[str] = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.lstrip().startswith("#include"):
            continue
        for text in LITERAL.findall(line):
            chars.update(re.sub(r"\\.", "", text))
    return chars


def charsets() -> dict[str, set[str]]:
    eat = LAUNCHER / "app_eat.c"
    token = LAUNCHER / "app_token.c"   # JSON keys only; its units are drawn in M.
    small: set[str] = set(DIGITS + " ")
    for path in sorted(LAUNCHER.glob("*.c")) + sorted(RUNTIME.glob("app_ui_*.c")):
        if path not in (eat, token):
            small |= literals(path)
    for meal in MEAL.findall(eat.read_text(encoding="utf-8")):
        small |= set(meal)
    medium = literals(eat) | literals(LAUNCHER / "app_weather.c") | set(DIGITS)
    for text in M_EXTRA:
        medium |= set(text)
    # l: timers and counters, plus "12.3" (Schulte).
    return {"s": small, "m": medium, "l": set(DIGITS + ":-,."), "x": set(DIGITS + ":-")}


FONTS = [
    # prefix, px, margin, opaque, tabular digits
    ("s", 24, 3, False, False),
    ("m", 36, 4, False, False),
    ("l", 64, 4, False, True),
    ("x", 136, 4, True, True),
]


def render_font(font_path: Path, prefix: str, size: int, margin: int, opaque: bool,
                tabular: bool, chars: set[str]) -> dict:
    font = ImageFont.truetype(str(font_path), size)
    box = size + 2 * margin
    baseline = margin + round(CJK_BASELINE * size)
    ordered = sorted(c for c in chars if c.isprintable())
    digit_adv = max(round(font.getlength(d)) for d in DIGITS)
    rows = math.ceil(len(ordered) / COLUMNS)
    columns = min(COLUMNS, len(ordered))
    sheet = Image.new("RGBA", (columns * box, rows * box), (0, 0, 0, 0))
    glyphs = []
    for index, ch in enumerate(ordered):
        adv = round(font.getlength(ch))
        if tabular and ch in DIGITS:
            adv = digit_adv
        if adv > 255 or adv > box:
            raise SystemExit(f"glyph {ch!r} too wide for {prefix}")
        x0 = (box - adv) // 2
        mask = Image.new("L", (box, box), 0)
        ImageDraw.Draw(mask).text((x0 + (adv - font.getlength(ch)) / 2, baseline), ch,
                                  font=font, fill=255, anchor="ls")
        if opaque:
            # Opaque cells store coverage as grey on black; the tint colours it.
            cell = Image.merge("RGBA", (mask, mask, mask, Image.new("L", mask.size, 255)))
        else:
            # Straight alpha: white ink, black where empty so the packer's
            # light-background flood fill never starts.
            ink = mask.point(lambda v: 255 if v else 0)
            cell = Image.merge("RGBA", (ink, ink, ink, mask))
        sheet.paste(cell, ((index % COLUMNS) * box, (index // COLUMNS) * box))
        pad = 0 if opaque else PACK_PAD
        glyphs.append((ord(ch), adv, x0 + pad))
    image = f"ui_font_{prefix}.png"
    sheet.save(HERE / image)
    manifest = {
        "image": image, "columns": columns, "rows": rows,
        "output_cell": box if opaque else box + 2 * PACK_PAD,
        "alpha_mode": "opaque" if opaque else "smooth",
        "frames": [{"name": f"{prefix}_{cp:04x}", "source_index": i}
                   for i, (cp, _, _) in enumerate(glyphs)],
    }
    (HERE / f"ui_font_{prefix}.json").write_text(json.dumps(manifest, indent=1) + "\n")
    y_off = margin + (0 if opaque else PACK_PAD)
    return {"prefix": prefix, "size": size, "y_off": y_off, "glyphs": glyphs, "opaque": opaque,
            "bytes": (manifest["output_cell"] ** 2) * len(glyphs) * (2 if opaque else 3)}


def render_icon() -> None:
    sheet = Image.open(HERE / "spritesheet.webp").convert("RGBA")
    cell = sheet.crop((0, 0, 192, 208))           # idle_0
    box = 132
    cell.thumbnail((box, box), Image.Resampling.LANCZOS)
    canvas = Image.new("RGBA", (box, box), (0, 0, 0, 0))
    canvas.alpha_composite(cell, ((box - cell.width) // 2, (box - cell.height) // 2))
    canvas.save(HERE / "ui_icon.png")
    manifest = {"image": "ui_icon.png", "columns": 1, "rows": 1, "output_cell": box + 2 * PACK_PAD,
                "alpha_mode": "smooth", "frames": [{"name": "icon_potato", "source_index": 0}]}
    (HERE / "ui_icon.json").write_text(json.dumps(manifest, indent=1) + "\n")


def write_header(fonts: list[dict], font_name: str) -> None:
    out = ["// SPDX-License-Identifier: Apache-2.0",
           f"// Generated by assets_src/make_ui_glyphs.py from {font_name}; do not edit.",
           "#pragma once", "#include <stdint.h>", "",
           "typedef struct { uint32_t cp; uint8_t adv; uint8_t ox; } ui_glyph_t;",
           "typedef struct {",
           "    const char *atlas;", "    char prefix;", "    uint8_t line_px;",
           "    uint8_t y_off;", "    uint8_t opaque;   /* Opaque cells: draw only the advance. */",
           "    uint16_t count;", "    const ui_glyph_t *glyphs;",
           "} ui_font_info_t;", ""]
    for font in fonts:
        rows = [f"{{0x{cp:04x}, {adv}, {ox}}}" for cp, adv, ox in font["glyphs"]]
        out.append(f"static const ui_glyph_t UI_GLYPHS_{font['prefix'].upper()}[] = {{")
        for i in range(0, len(rows), 6):
            out.append("    " + ", ".join(rows[i:i + 6]) + ",")
        out.append("};")
    out.append("")
    out.append("static const ui_font_info_t UI_FONTS[] = {")
    for font in fonts:
        p = font["prefix"]
        out.append(f"    {{\"ui_font_{p}.atlas\", '{p}', {font['size']}, {font['y_off']}, "
                   f"{int(font['opaque'])}, {len(font['glyphs'])}, UI_GLYPHS_{p.upper()}}},")
    out.append("};")
    HEADER.write_text("\n".join(out) + "\n")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--font", type=Path,
                        default=next((f for f in FONT_CANDIDATES if f.exists()), None))
    args = parser.parse_args()
    if not args.font or not args.font.exists():
        raise SystemExit("no CJK font found; pass --font")
    sets = charsets()
    fonts = [render_font(args.font, p, size, margin, opaque, tabular, sets[p])
             for p, size, margin, opaque, tabular in FONTS]
    render_icon()
    write_header(fonts, args.font.name)
    for font in fonts:
        print(f"{font['prefix']}: {len(font['glyphs'])} glyphs, {font['bytes'] / 1024:.0f} KiB")


if __name__ == "__main__":
    main()
