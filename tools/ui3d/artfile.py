"""Write artwork in the form the plugin embeds: assets/ui/art/<name>.jpg and .alpha.

    save("leslie.cabinet", rgba)           rgba: numpy uint8 (h, w, 3 or 4), straight alpha

Frame strips are one tall image with the frames stacked top to bottom. The JPEG
is baseline and 4:4:4 because that is all src/ui/Jpeg.cpp reads, with a restart
marker after every row of blocks so that one frame can be read alone. Keep one file
under 12 MB and 65535 pixels on a side.
"""
import os
import struct

import numpy as np
from PIL import Image

ART = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "ui", "art")


def bleed(rgb, alpha, steps=6):
    """Spread edge colour into the transparent surround so JPEG blocks do not ring."""
    c, known = rgb.astype(np.float32), alpha > 24
    c[~known] = 0
    k = known.astype(np.float32)
    for _ in range(steps):
        total, weight = np.zeros_like(c), np.zeros_like(k)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            total += np.roll(c * k[..., None], (dy, dx), (0, 1))
            weight += np.roll(k, (dy, dx), (0, 1))
        fresh = (k == 0) & (weight > 0)
        c[fresh] = total[fresh] / weight[fresh][:, None]
        k[fresh] = 1
    if k.any():
        c[k == 0] = c[k > 0].mean(axis=0)
    return np.clip(c + 0.5, 0, 255).astype(np.uint8)


def encode_alpha(alpha):
    h, w = alpha.shape
    out, flat = bytearray(b"B3A1" + struct.pack("<HH", w, h)), alpha.reshape(-1)
    edges = np.flatnonzero(np.diff(flat)) + 1
    starts = np.concatenate(([0], edges))
    lengths = np.diff(np.concatenate((starts, [flat.size])))
    literal = bytearray()

    def flush():
        for i in range(0, len(literal), 128):
            part = literal[i:i + 128]
            out.append(len(part) - 1)
            out.extend(part)
        literal.clear()

    for s, n in zip(starts.tolist(), lengths.tolist()):
        v = int(flat[s])
        if v in (0, 255) and n > 1:
            flush()
            base = 0xC0 if v else 0x80
            while n:
                take = min(n, 65535)
                if take < 64:
                    out.append(base | (take - 1))
                else:
                    out.append(base | 63)
                    out.extend(struct.pack("<H", take))
                n -= take
        else:
            literal.extend(bytes([v]) * n)
    flush()
    return bytes(out)


def save(name, pixels, quality=92):
    os.makedirs(ART, exist_ok=True)
    jpg, mask = os.path.join(ART, name + ".jpg"), os.path.join(ART, name + ".alpha")
    rgb = pixels[..., :3] if pixels.ndim == 3 else pixels
    if os.path.exists(mask):
        os.remove(mask)
    if pixels.ndim == 3 and pixels.shape[2] == 4 and (pixels[..., 3] < 255).any():
        rgb = bleed(rgb, pixels[..., 3])
        with open(mask, "wb") as f:
            f.write(encode_alpha(pixels[..., 3]))
    Image.fromarray(rgb).save(jpg, quality=quality, subsampling=0, optimize=True, progressive=False, restart_marker_rows=1)
    return sum(os.path.getsize(p) for p in (jpg, mask) if os.path.exists(p))


def save_mask(name, alpha):
    os.makedirs(ART, exist_ok=True)
    with open(os.path.join(ART, name + ".alpha"), "wb") as f:
        f.write(encode_alpha(alpha))
