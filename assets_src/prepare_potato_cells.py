#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pad every 192x208 Codex pet cell onto a black 208x208 square, then drop the
5 px border that is black in every frame: 198x198 cells (about 590 KB less).

The Codex v2 atlas (8 columns x 11 rows) has transparent, non-square cells.
The engine's opaque atlas format expects square cells, and the AMOLED scene is
pure black, so compositing onto black here keeps the look identical while
storing RGB565 only (no alpha plane). Output: potato_cells.png next to this file.
"""
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
SOURCE = HERE / "spritesheet.webp"
OUTPUT = HERE / "potato_cells.png"
COLUMNS, ROWS = 8, 11
CELL_W, CELL_H = 192, 208
PADDED = 208                 # Black square each cell is centred on...
BORDER = 5                   # ...minus this border, black in every frame (checked below).
SQUARE = PADDED - 2 * BORDER
RGB565_LOW = (8, 4, 8)       # Smallest R, G, B values RGB565 keeps above zero.


def main() -> None:
    sheet = Image.open(SOURCE).convert("RGBA")
    expected = (COLUMNS * CELL_W, ROWS * CELL_H)
    if sheet.size != expected:
        raise SystemExit(f"{SOURCE.name}: expected {expected}, got {sheet.size}")
    out = Image.new("RGB", (COLUMNS * SQUARE, ROWS * SQUARE), (0, 0, 0))
    inner = (BORDER, BORDER, PADDED - BORDER, PADDED - BORDER)
    for row in range(ROWS):
        for col in range(COLUMNS):
            cell = sheet.crop((col * CELL_W, row * CELL_H,
                               (col + 1) * CELL_W, (row + 1) * CELL_H))
            square = Image.new("RGBA", (PADDED, PADDED), (0, 0, 0, 255))
            square.alpha_composite(cell, ((PADDED - CELL_W) // 2, (PADDED - CELL_H) // 2))
            rgb = square.convert("RGB")
            # Dropping the border must lose nothing that survives RGB565.
            ring = rgb.copy()
            ring.paste((0, 0, 0), inner)
            lit = [band.point(lambda v, low=low: 255 if v >= low else 0).getbbox()
                   for band, low in zip(ring.split(), RGB565_LOW)]
            if any(lit):
                raise SystemExit(f"cell {row},{col}: art reaches the {BORDER} px border; lower BORDER")
            out.paste(rgb.crop(inner), (col * SQUARE, row * SQUARE))
    out.save(OUTPUT)


if __name__ == "__main__":
    main()
