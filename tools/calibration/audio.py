"""WAV input/output and level measures. Standard library only.

Samples are floats where 1.0 is digital full scale. Nothing here is a volt or a
pascal; a measurement profile has to supply that conversion.
"""

import math
import struct
from array import array
import sys


def read_wav(path):
    """Return (rate, [channel lists]) for PCM16/24/32 or float32 WAV."""
    with open(path, "rb") as stream:
        data = stream.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")
    position, form, body = 12, None, None
    while position + 8 <= len(data):
        name, size = struct.unpack_from("<4sI", data, position)
        chunk = data[position + 8:position + 8 + size]
        if len(chunk) != size:
            raise ValueError(f"{path}: truncated chunk")
        if name == b"fmt ":
            form = chunk
        elif name == b"data":
            body = chunk
        position += 8 + size + (size & 1)
    if form is None or body is None or len(form) < 16:
        raise ValueError(f"{path}: missing fmt or data chunk")
    tag, channels, rate, _, _, bits = struct.unpack_from("<HHIIHH", form)
    if tag == 0xFFFE and len(form) >= 26:
        tag = struct.unpack_from("<H", form, 24)[0]
    if not 1 <= channels <= 16 or rate <= 0:
        raise ValueError(f"{path}: unsupported layout")
    if (tag, bits) in ((3, 32), (1, 16), (1, 32)):
        code = "f" if tag == 3 else ("h" if bits == 16 else "i")
        values = array(code, body[:len(body) // (bits // 8) * (bits // 8)])
        if sys.byteorder == "big":
            values.byteswap()
        scale = 1.0 if tag == 3 else 1.0 / (1 << (bits - 1))
        samples = [v * scale for v in values]
    elif (tag, bits) == (1, 24):
        samples = [int.from_bytes(body[i:i + 3], "little", signed=True) / 8388608.0
                   for i in range(0, len(body) - 2, 3)]
    else:
        raise ValueError(f"{path}: unsupported format {tag}/{bits}")
    if not all(map(math.isfinite, samples)):
        raise ValueError(f"{path}: nonfinite samples")
    frames = len(samples) // channels
    return rate, [samples[c:frames * channels:channels] for c in range(channels)]


def write_wav(path, rate, channels):
    """Write float32 WAV, so gain changes never clip or quantise."""
    values = array("f", [0.0]) * (len(channels) * len(channels[0]))
    for index, channel in enumerate(channels):
        values[index::len(channels)] = array("f", channel)
    if sys.byteorder == "big":
        values.byteswap()
    body = values.tobytes()
    block = 4 * len(channels)
    with open(path, "wb") as stream:
        stream.write(struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(body), b"WAVE",
                                 b"fmt ", 16, 3, len(channels), rate, rate * block, block,
                                 32, b"data", len(body)))
        stream.write(body)


def db(value, floor=-200.0):
    return max(floor, 20.0 * math.log10(value)) if value > 0.0 else floor


def rms(samples):
    return math.sqrt(math.fsum(v * v for v in samples) / len(samples)) if samples else 0.0


def peak(samples):
    return max(map(abs, samples), default=0.0)


def _biquad(samples, b0, b1, b2, a1, a2):
    out = [0.0] * len(samples)
    x1 = x2 = y1 = y2 = 0.0
    for i, x in enumerate(samples):
        y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, x, y1, y
        out[i] = y
    return out


def k_weight(rate, samples):
    """ITU-R BS.1770 K weighting, re-derived for any sample rate."""
    k = math.tan(math.pi * 1681.974450955533 / rate)
    vh = 10.0 ** (3.999843853973347 / 20.0)
    vb = vh ** 0.4996667741545416
    q = 0.7071752369554196
    a0 = 1.0 + k / q + k * k
    stage = _biquad(samples, (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0,
                    (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0,
                    (1.0 - k / q + k * k) / a0)
    k = math.tan(math.pi * 38.13547087602444 / rate)
    q = 0.5003270373238773
    a0 = 1.0 + k / q + k * k
    return _biquad(stage, 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0,
                   (1.0 - k / q + k * k) / a0)


def loudness(rate, channels):
    """Integrated loudness in LUFS (BS.1770 gating); None when all gated out.

    Material shorter than one 400 ms block is measured as a single block.
    """
    weighted = [k_weight(rate, c) for c in channels]
    size, hop = int(0.4 * rate), int(0.1 * rate)
    frames = len(channels[0])
    starts = range(0, frames - size + 1, hop) if frames >= size else [0]
    powers = [sum(math.fsum(v * v for v in c[s:s + size]) / len(c[s:s + size]) for c in weighted)
              for s in starts]

    def lufs(power):
        return -0.691 + 10.0 * math.log10(power)

    gated = [p for p in powers if p > 0.0 and lufs(p) > -70.0]
    if not gated:
        return None
    relative = lufs(math.fsum(gated) / len(gated)) - 10.0
    gated = [p for p in gated if lufs(p) > relative]
    return lufs(math.fsum(gated) / len(gated))


def true_peak(samples):
    """4x windowed-sinc peak estimate, searched around the larger samples."""
    top = peak(samples)
    if top == 0.0:
        return 0.0
    taps = []
    for phase in (0.25, 0.5, 0.75):
        row = []
        for n in range(-15, 17):
            x = n - phase
            row.append(math.sin(math.pi * x) / (math.pi * x)
                       * (0.5 + 0.5 * math.cos(math.pi * x / 17.0)))
        taps.append(row)
    result = top
    for i in range(15, len(samples) - 16):
        if abs(samples[i]) < 0.5 * top:
            continue
        window = samples[i - 15:i + 17]
        for row in taps:
            result = max(result, abs(sum(map(float.__mul__, row, window))))
    return result


def levels(rate, channels):
    """Level, headroom and stereo measures of one render."""
    mono_rms = rms([sum(frame) / len(channels) for frame in zip(*channels)])
    all_peak = max(map(peak, channels))
    all_rms = math.sqrt(sum(rms(c) ** 2 for c in channels) / len(channels))
    result = {
        "sample_peak_dbfs": db(all_peak),
        "true_peak_dbfs": db(max(map(true_peak, channels))),
        "rms_dbfs": db(all_rms),
        "crest_db": db(all_peak) - db(all_rms) if all_rms else 0.0,
        "loudness_lufs": loudness(rate, channels),
        "clipped_samples": sum(1 for c in channels for v in c if abs(v) >= 1.0),
        "mono_sum_change_db": db(mono_rms) - db(all_rms) if all_rms else 0.0,
    }
    if len(channels) == 2:
        left, right = channels
        scale = rms(left) * rms(right) * len(left)
        result["stereo_correlation"] = (
            math.fsum(map(float.__mul__, left, right)) / scale if scale else None)
    return result
