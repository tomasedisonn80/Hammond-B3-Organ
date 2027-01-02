"""Signal analyses shared by the render suite and hardware comparisons.

Each function states what it estimates. Estimates on mixed or reverberant
material are weaker than on isolated tones; callers choose the right one.
"""

import cmath
import math

from .audio import db, peak, rms


def fft(values):
    """Iterative radix-2 FFT; the length must be a power of two."""
    size = len(values)
    if size == 0 or size & (size - 1):
        raise ValueError("FFT length must be a power of two")
    out = [complex(v) for v in values]
    j = 0
    for i in range(1, size):
        bit = size >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j |= bit
        if i < j:
            out[i], out[j] = out[j], out[i]
    length = 2
    while length <= size:
        half = length // 2
        twiddles = [cmath.exp(-2j * math.pi * k / length) for k in range(half)]
        for start in range(0, size, length):
            for k in range(half):
                a = out[start + k]
                b = out[start + k + half] * twiddles[k]
                out[start + k] = a + b
                out[start + k + half] = a - b
        length *= 2
    return out


def _window(size):
    """Four-term Blackman-Harris window (-92 dB sidelobes)."""
    return [0.35875 - 0.48829 * math.cos(2 * math.pi * i / size)
            + 0.14128 * math.cos(4 * math.pi * i / size)
            - 0.01168 * math.cos(6 * math.pi * i / size) for i in range(size)]


def tone(samples, rate, frequency):
    """Windowed amplitude and phase (cosine reference) at one frequency."""
    window = _window(len(samples))
    step = cmath.exp(-2j * math.pi * frequency / rate)
    rotator, total = 1 + 0j, 0j
    for value, weight in zip(samples, window):
        total += value * weight * rotator
        rotator *= step
    result = 2.0 * total / math.fsum(window)
    return abs(result), cmath.phase(result)


def spectrum(samples, rate, size=32768):
    """Amplitude spectrum of the middle of the signal, and its bin spacing."""
    size = min(size, 1 << (len(samples).bit_length() - 1))
    start = (len(samples) - size) // 2
    window = _window(size)
    bins = fft([v * w for v, w in zip(samples[start:start + size], window)])
    scale = 2.0 / math.fsum(window)
    return [abs(b) * scale for b in bins[:size // 2]], rate / size


def peaks(samples, rate, count=8, floor_db=-90.0):
    """Strongest spectral lines as (hertz, dBFS), parabolically refined."""
    magnitudes, spacing = spectrum(samples, rate)
    found = []
    for k in range(5, len(magnitudes) - 1):
        a, b, c = magnitudes[k - 1], magnitudes[k], magnitudes[k + 1]
        if b > a and b >= c and db(b) > floor_db:
            la, lb, lc = db(a), db(b), db(c)
            curve = la - 2 * lb + lc
            offset = 0.5 * (la - lc) / curve if curve else 0.0
            found.append(((k + offset) * spacing, lb - 0.25 * (la - lc) * offset))
    return sorted(found, key=lambda item: -item[1])[:count]


def harmonics(samples, rate, fundamental, count=10):
    """Harmonic levels, phases relative to the fundamental, and THD."""
    rows = []
    for n in range(1, count + 1):
        if n * fundamental >= 0.48 * rate:
            break
        amplitude, phase = tone(samples, rate, n * fundamental)
        rows.append((n, amplitude, phase))
    base = rows[0]
    distortion = math.sqrt(sum(a * a for _, a, _ in rows[1:]))
    return {
        "fundamental_hz": fundamental,
        "harmonics": [{"n": n, "dbfs": db(a),
                       "relative_phase_rad": math.remainder(p - n * base[2], 2 * math.pi)}
                      for n, a, p in rows],
        "thd_percent": 100.0 * distortion / base[1] if base[1] else None,
    }


def intermodulation(samples, rate, f1, f2):
    """Second and third order products of a two-tone test, relative to the tones."""
    reference = tone(samples, rate, f1)[0] + tone(samples, rate, f2)[0]
    products = {"f2-f1": f2 - f1, "f2+f1": f2 + f1, "2f1-f2": 2 * f1 - f2, "2f2-f1": 2 * f2 - f1}
    return {name: db(tone(samples, rate, f)[0]) - db(reference / 2)
            for name, f in products.items() if 0 < f < 0.48 * rate}


def envelope(samples, rate, window_s=0.002):
    """Peak envelope in consecutive windows, and the window length in seconds."""
    size = max(1, int(window_s * rate))
    return [peak(samples[i:i + size]) for i in range(0, len(samples), size)], size / rate


def transient(samples, rate, window_s=0.002):
    """Onset, 10-90 % attack, decay to -20 dB and release tail of one event.

    A window shorter than a low note's period follows the waveform, so pass a
    window of at least one period for tones below about 500 Hz.
    """
    env, step = envelope(samples, rate, window_s)
    top = max(env, default=0.0)
    if top == 0.0:
        return None
    onset = next(i for i, v in enumerate(env) if v > 0.01 * top)
    low = next(i for i, v in enumerate(env) if v >= 0.1 * top)
    high = next(i for i, v in enumerate(env) if v >= 0.9 * top)
    top_index = env.index(top)
    decayed = next((i for i in range(top_index, len(env)) if env[i] < 0.1 * top), None)
    last = max(i for i, v in enumerate(env) if v > 0.001 * top)
    return {
        "onset_s": onset * step,
        "attack_10_90_s": (high - low) * step,
        "peak_dbfs": db(top),
        "decay_to_minus_20db_s": None if decayed is None else (decayed - top_index) * step,
        "end_minus_60db_s": (last + 1) * step,
    }


def percussion_decay(samples, rate, frequency, window_s=0.02):
    """Decay of one partial: level track, and seconds per 20 dB from a line fit."""
    size, hop = int(window_s * rate), int(window_s * rate / 2)
    track = [db(tone(samples[i:i + size], rate, frequency)[0])
             for i in range(0, len(samples) - size + 1, hop)]
    if not track:
        return None
    top = max(track)
    start = track.index(top)
    points = []
    for i in range(start, len(track)):
        if track[i] < top - 20.0:
            break
        points.append((i * hop / rate, track[i]))
    if len(points) < 3:
        return None
    mean_t = sum(t for t, _ in points) / len(points)
    mean_v = sum(v for _, v in points) / len(points)
    slope = (sum((t - mean_t) * (v - mean_v) for t, v in points)
             / sum((t - mean_t) ** 2 for t, _ in points))
    residual = math.sqrt(sum((v - mean_v - slope * (t - mean_t)) ** 2 for t, v in points)
                         / len(points))
    return {"initial_dbfs": top, "fit_rms_error_db": residual,
            "seconds_per_20db": -20.0 / slope if slope < 0 else None}


def _lowpass(cutoff, rate):
    half = int(2.0 * rate / cutoff)
    taps = []
    for n in range(-half, half + 1):
        x = 2.0 * cutoff / rate * n
        sinc = 1.0 if n == 0 else math.sin(math.pi * x) / (math.pi * x)
        taps.append(sinc * (0.54 + 0.46 * math.cos(math.pi * n / half)))
    total = sum(taps)
    return [t / total for t in taps]


def demodulate(samples, rate, carrier, bandwidth=None, frame_rate=500.0):
    """Quadrature demodulation around a carrier: (frame rate, [complex])."""
    bandwidth = bandwidth or min(0.4 * carrier, 120.0)
    hop = max(1, int(rate / frame_rate))
    taps = _lowpass(bandwidth, rate)
    step = cmath.exp(-2j * math.pi * carrier / rate)
    rotator, mixed = 2 + 0j, []
    for value in samples:
        mixed.append(value * rotator)
        rotator *= step
    frames = [sum(map(complex.__mul__, mixed[i:i + len(taps)], map(complex, taps)))
              for i in range(0, len(mixed) - len(taps) + 1, hop)]
    return rate / hop, frames


def _dominant_rate(track, frame_rate, low=0.3, high=12.0):
    mean = sum(track) / len(track)
    # Hann: the narrow main lobe resolves slow rotors in short windows.
    window = [0.5 - 0.5 * math.cos(2 * math.pi * i / len(track)) for i in range(len(track))]
    centred = [(v - mean) * w for v, w in zip(track, window)]

    def power(f):
        step = cmath.exp(-2j * math.pi * f / frame_rate)
        rotator, total = 1 + 0j, 0j
        for value in centred:
            total += value * rotator
            rotator *= step
        return abs(total)

    grid = [low + 0.05 * i for i in range(int((high - low) / 0.05) + 1)]
    return max(grid, key=power)


def modulation(samples, rate, carrier, bandwidth=None):
    """Amplitude and frequency modulation of one partial (scanner, rotors)."""
    frame_rate, frames = demodulate(samples, rate, carrier, bandwidth)
    if len(frames) < 64:
        return None
    amplitude = [abs(z) for z in frames]
    mean = sum(amplitude) / len(amplitude)
    if mean < 1e-6:
        return None
    deviation = [cmath.phase(b * a.conjugate()) * frame_rate / (2 * math.pi)
                 for a, b in zip(frames, frames[1:])]
    offset = sum(deviation) / len(deviation)
    ordered = sorted(deviation)
    edge = len(ordered) // 100
    up, down = ordered[-1 - edge], ordered[edge]
    return {
        "carrier_hz": carrier + offset,
        "carrier_dbfs": db(mean),
        "am_depth": (max(amplitude) - min(amplitude)) / (max(amplitude) + min(amplitude)),
        "fm_peak_to_peak_cents": 1200.0 * math.log2((carrier + up) / (carrier + down))
        if carrier + down > 0 else None,
        "rate_hz": _dominant_rate(deviation, frame_rate),
    }


def sidebands(samples, rate, carrier, spacing, count=5):
    """Levels of carrier +/- k*spacing relative to the carrier."""
    base = db(tone(samples, rate, carrier)[0])
    return {str(k): db(tone(samples, rate, carrier + k * spacing)[0]) - base
            for k in range(-count, count + 1) if k and 0 < carrier + k * spacing < 0.48 * rate}


def rotor_transition(samples, rate, carrier, bandwidth=None):
    """Rotation rate per revolution, from the envelope of a partial.

    Each period between upward crossings of the smoothed envelope gives one
    rate; a median of three removes extra crossings from cabinet reflections.
    Timing resolution is about one revolution, reported as uncertainty.
    """
    frame_rate, frames = demodulate(samples, rate, carrier, bandwidth, 200.0)
    half = int(0.025 * frame_rate)
    amplitude = [abs(z) for z in frames]
    smooth = [sum(amplitude[i - half:i + half + 1]) / (2 * half + 1)
              for i in range(half, len(amplitude) - half)]
    if not smooth:
        return None
    # A local mean and swing follow level changes between the two speeds.
    reach = int(0.75 * frame_rate)
    crossings, armed = [], False
    for i, value in enumerate(smooth):
        local = smooth[max(0, i - reach):i + reach + 1]
        mean = sum(local) / len(local)
        hysteresis = 0.2 * (max(local) - min(local))
        if value < mean - hysteresis:
            armed = True
        elif armed and value > mean:
            armed = False
            crossings.append((i + half) / frame_rate)
    if len(crossings) < 5:
        return None
    periods = [((a + b) / 2, 1.0 / (b - a)) for a, b in zip(crossings, crossings[1:])]
    track = [(periods[i][0], sorted(r for _, r in periods[i - 1:i + 2])[1])
             for i in range(1, len(periods) - 1)]
    start, end = track[0][1], track[-1][1]
    result = {"initial_rate_hz": start, "final_rate_hz": end,
              "time_uncertainty_s": 1.0 / max(0.5, min(start, end)),
              "track": [[t, r] for t, r in track], "t10_s": None, "t90_s": None}
    if abs(end - start) > 1.0:
        progress = [(t, (r - start) / (end - start)) for t, r in track]
        result["t10_s"] = next((t for t, p in progress if p >= 0.1), None)
        result["t90_s"] = next((t for t, p in progress if p >= 0.9), None)
    return result


def impulse_response(samples, rate, threshold_db=-40.0):
    """Arrival times of discrete reflections and Schroeder decay of an IR."""
    top = peak(samples)
    if top == 0.0:
        return None
    limit = top * 10.0 ** (threshold_db / 20.0)
    direct = next(i for i, v in enumerate(samples) if abs(v) >= limit)
    spacing = max(1, int(0.0002 * rate))
    arrivals, last = [], -spacing
    for i in range(direct, min(len(samples) - 1, direct + int(0.02 * rate))):
        value = abs(samples[i])
        if (value >= limit and value >= abs(samples[i - 1]) and value >= abs(samples[i + 1])
                and i - last >= spacing):
            arrivals.append({"after_direct_ms": 1000.0 * (i - direct) / rate,
                             "dbfs": db(value)})
            last = i
    energy, total = [], 0.0
    for value in reversed(samples[direct:]):
        total += value * value
        energy.append(total)
    energy.reverse()

    def reach(level):
        return next((i for i, e in enumerate(energy)
                     if e <= total * 10.0 ** (level / 10.0)), None)

    t5, t35 = reach(-5.0), reach(-35.0)
    return {"direct_s": direct / rate, "arrivals": arrivals[:32],
            "rt60_from_t30_s": None if t5 is None or t35 is None else 2.0 * (t35 - t5) / rate}


def gain_phase(reference, test, rate, frequencies):
    """Test-over-reference gain and phase at the given frequencies."""
    size = min(len(reference), len(test))
    rows = []
    for f in frequencies:
        a, pa = tone(reference[:size], rate, f)
        b, pb = tone(test[:size], rate, f)
        rows.append({"hz": f, "gain_db": db(b) - db(a),
                     "phase_rad": math.remainder(pb - pa, 2 * math.pi)})
    return rows


def best_alignment(reference, test, max_lag):
    """Lag (samples) and correlation that best align test to reference."""
    size = 1
    while size < min(len(reference), 65536) + max_lag:
        size *= 2
    a = fft((reference[:65536] + [0.0] * size)[:size])
    b = fft((test[:65536] + [0.0] * size)[:size])
    product = fft([(x * y.conjugate()) for x, y in zip(b, a)])
    # A forward FFT of the cross spectrum is its inverse with the lag negated.
    lags = range(-max_lag, max_lag + 1)
    lag = max(lags, key=lambda k: abs(product[-k % size].real))
    left = reference[max(0, -lag):]
    right = test[max(0, lag):]
    size = min(len(left), len(right))
    scale = rms(left[:size]) * rms(right[:size]) * size
    correlation = math.fsum(map(float.__mul__, left[:size], right[:size])) / scale if scale else 0.0
    return lag, correlation
