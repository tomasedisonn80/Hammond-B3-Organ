# Recording a real B-3 and Leslie for comparison

No hardware has been recorded for this project. This is the session to run when
one is available. It adds the shot list for the production sound; permissions,
file custody and safety follow [CAPTURE_PROTOCOL.md](CAPTURE_PROTOCOL.md).
Internal electrical measurements are for a qualified technician with suitable
equipment only.

## Record before playing

- Organ model and serial, AO-28 chassis revision, known modifications, servicing
  and recap history.
- Leslie 122 model and serial, amplifier revision, drivers. Keep any 147 session
  separate.
- Mains voltage and frequency, generator and rotor motor condition, room
  temperature, warm-up time (at least 30 minutes).
- Expression positions as measured marks on the pedal travel: 0, 25, 50, 75, 100 %.
- Microphone models, serials, patterns; distance, height, angle and spacing, with
  photographs. Interface, gain settings and a calibrator or reference tone.
- Room dimensions, treatment and an impulse response or clap at each mic position.

Record 24-bit, 96 kHz, no processing, no normalising, one gain setting per block.
Take two takes of every item: the second is the hardware-versus-hardware control.

## Shot list

Capture the console output and the microphones together where possible, so the
dry organ and the cabinet can be judged apart.

| Block | Takes | Measured with |
|---|---|---|
| Each drawbar alone on low, middle and high C | 27 | harmonics |
| Every key, 8' only, both manuals; every pedal | all | harmonics, transient |
| Shared wheel: 8' on C4, 4' on C3, then both | 3 | harmonics, gain/phase |
| 888000000, 888800000, 888888888 at five expression marks | 15 | levels, harmonics |
| Slow and fast key presses and releases, one key, 20 each | 40 | transient |
| Percussion: four switch settings, gaps of 0, 10, 30, 60, 120, 300 ms | 10 | percussion |
| V1, V2, V3, C1, C2, C3 on A: 110, 220, 440, 880 Hz and 2, 4 kHz | 36 | modulation |
| Rotors slow, fast; speed up, slow down (30 s each side) | 4 | modulation, rotor |
| Stationary rotors at 0, 90, 180, 270 degrees, sweep, if safely possible | 4 | impulse |
| Each mic position: close, medium, far | 3 | levels, impulse |
| Dense chords, two-tone pairs, idle noise | as needed | intermodulation, levels |
| Original improvised gestures: comping, glissandi, smears, swell pedal | 10 | listening |

## Keep fitting and judging apart

Assign whole sessions to `calibration` or `validation` before looking at them.
Record each in a measurement profile (`data/measurement-profile.schema.json`)
with its SHA-256, and admit it:

    python3 tools/validate_measurement_profile.py profile.json --files recordings/

The validator rejects a recording or session used on both sides, a value fitted
from held-out material, a hardware claim without a recording and uncertainty, and
synthetic data labelled as a hardware measurement. Raise `revision` whenever a
value changes. The engine does not load these profiles yet.
