# Measuring and listening

Nothing here establishes that the instrument sounds like a particular B-3.
Without hardware recordings, physical equivalence is unverified.

## Reference renders

    cmake --preset release && cmake --build --preset release --target hammond_reference_render hammond_profile
    python3 tools/render_suite.py --baseline-ref <commit>

This renders 50 original diagnostic cases from `out/render-suite/`: `improved`
and, with `--baseline-ref`, `baseline`. `full.wav` is the complete instrument,
`preamp.wav` leaves out the Leslie and spring, `dry.wav` is the engine's dry
bypass. Originals are unnormalised float WAV. `*.matched.wav` are listening
copies at one loudness per case (BS.1770 integrated, at most -23 LUFS, no
clipping). `report.json` holds the measurements and `report.md` a summary.
`--only <name>` renders a single case. Renders use organ serial 0, seed 42 and
block 256, and are not stored in Git.

`--baseline-ref` compiles the current renderer against that commit, so it works
back to the commit that has the parameters the scores use.

## Measuring one file or comparing two

    python3 tools/measure.py take.wav --analysis modulation --carrier 880
    python3 tools/measure.py hardware.wav model.wav --analysis harmonics --carrier 261.63

With two files the first is the reference. The report has both measurements,
their differences, the best alignment, the level-matched residual and gain/phase
at the reference's strongest lines.

Limits: tone analyses assume one dominant partial near the carrier; run them on
isolated notes and the steady part of a take. The frequency-swing figure for a
Leslie or scanner includes reflections and sidebands, so compare it between
renders and do not read it as a physical depth. Rotor transition times are resolved to
about one revolution (roughly a second from or to chorale), and are measured
from the start of the analysis window (`window_s`). Impulse analysis needs a true impulse
response, not programme material. True peak is a 4x interpolation estimate.
Loudness is not a quality score.

## Blind listening

Write `trials.json`:

    [{"excerpt": "comping", "domain": "leslie", "systems": ["original", "improved"],
      "a": "out/render-suite/10-jazz-chords/baseline/full.wav",
      "b": "out/render-suite/10-jazz-chords/improved/full.wav"}]

    python3 tools/listening_test.py make trials.json out/session --repeats 4
    python3 tools/listening_test.py score out/session/key.json answers-*.json

Give listeners the session folder without `key.json`; `index.html` plays the
trials and saves their answers. Pairs are matched within 0.1 LU and the order is
random. Use `"domain": "dry"` with `dry.wav` or `preamp.wav` so the organ and the
cabinet are judged separately. With recordings, add `hardware` versus `improved`
items and `hardware` versus `hardware` controls. ABX needs takes that are
synchronised and comparable; use preference trials for separate performances.

Decide the number of listeners and trials before starting. Sixteen ABX trials
need 12 correct for p < 0.05, and a listener who hears the difference 70 % of the
time will miss that more often than not. A null result is not equivalence.
