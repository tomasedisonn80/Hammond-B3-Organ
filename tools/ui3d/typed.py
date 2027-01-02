"""The preset pad's typewriter as a sheet of struck letters.

Same machine as the printed pages of book.py: every slug sits off true in its
own way. Each letter is struck twice so a doubled one does not repeat itself.
"""
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont
import random

FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "ui", "fonts")
PITCH = 8.15                     # logical pixels per character, as in book.py
CELL_W, CELL_H, BASE = 32, 40, 28  # artwork pixels; the baseline is BASE down
COLUMNS = 32
CODES = [*range(33, 127), *range(161, 256)]


def strike(font, bold, ch, habit, rnd, grain):
    k = 4                        # drawn large, then reduced
    size = (CELL_W * k, CELL_H * k)
    at = (size[0] / 2, BASE * k)
    thin, fat = Image.new("L", size, 0), Image.new("L", size, 0)
    ImageDraw.Draw(thin).text(at, ch, 255, font, anchor="ms")
    ImageDraw.Draw(fat).text(at, ch, 255, bold, anchor="ms")
    hx, hy, tilt, press = habit
    img = Image.blend(thin, fat, 0.85).rotate(tilt + rnd.gauss(0, 0.25), Image.BICUBIC, center=at,
                                              translate=((hx + rnd.gauss(0, 0.05)) * 2 * k, (hy + rnd.gauss(0, 0.05)) * 2 * k))
    a = np.asarray(img.resize((CELL_W, CELL_H), Image.BOX), np.float32) / 255.0
    blot = np.asarray(Image.fromarray(grain.normal(0, 1, (CELL_H // 3, CELL_W // 3)).astype(np.float32)).resize((CELL_W, CELL_H), Image.BICUBIC))
    gx, gy = np.meshgrid(np.linspace(-1, 1, CELL_W), np.linspace(-1, 1, CELL_H))
    lean = 1.0 + 0.16 * (gx * rnd.gauss(0, 1) + gy * rnd.gauss(0, 1))
    return np.clip(1.25 * a * press * rnd.uniform(0.84, 1.0) * lean * (1.0 + 0.16 * blot), 0, 1)


def atlas():
    """Coverage of every letter, and the lines that describe it to PresetsView."""
    rnd, grain = random.Random(31), np.random.default_rng(31)
    size = round(PITCH / 0.6 * 2 * 4)
    font = ImageFont.truetype(os.path.join(FONTS, "CourierPrime-Regular.ttf"), size)
    bold = ImageFont.truetype(os.path.join(FONTS, "CourierPrime-Bold.ttf"), size)
    n = len(CODES) * 2
    sheet = np.zeros(((n + COLUMNS - 1) // COLUMNS * CELL_H, COLUMNS * CELL_W), np.uint8)
    for i, code in enumerate(CODES):
        habit = (rnd.gauss(0, 0.16), rnd.gauss(0, 0.22), rnd.gauss(0, 0.7), rnd.uniform(0.86, 1.0))
        for twice in range(2):
            c = i * 2 + twice
            x, y = c % COLUMNS * CELL_W, c // COLUMNS * CELL_H
            sheet[y:y + CELL_H, x:x + CELL_W] = np.round(strike(font, bold, chr(code), habit, rnd, grain) * 255)
    return sheet, [
        "// Struck letters: cells in rows, two strikes of each, '!' to '~' and then U+00A1 to U+00FF.\n",
        f"constexpr int kTypeWidth = {CELL_W}, kTypeHeight = {CELL_H}, kTypeBase = {BASE}, kTypeColumns = {COLUMNS};\n",
        f"constexpr float kTypePitch = {PITCH}F; // Logical pixels.\n"]


if __name__ == "__main__":
    Image.fromarray(atlas()[0]).save("typed.png")
