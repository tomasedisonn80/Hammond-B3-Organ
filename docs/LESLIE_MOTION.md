# Leslie rotor motion and Doppler

`src/dsp/LeslieMotion.h` gives each horn path the rotor angle at the moment its
sound left the mouth. `LeslieCabinet.h` uses it for the direct path, the cabinet
walls (together with the panel visibility of `LeslieGeometry.h`) and the room.

- Problem reproduced: the cabinet computes delay, beam and louvre angle from the
   rotor angle at reception time. Over the paths tested the angle is wrong by up
   to 42.6 degrees.
- Root cause: no retarded-time solve.
- Solution: `dsp::emission()` gives the emission-time angle, distance, delay and
   moving-source gain for the source or any mirrored image. One Newton step,
   three square roots, no trigonometry, no allocation.
- Measured against an 80-step bisection: delay error 0.14 us, angle error
   0.008 degrees, gain error 0.0005. With the patch applied, a 2 kHz tone on
   tremolo swings 1925.0-2064.9 Hz (1925.4-2062.8 before) and carrier sidebands
   move by up to 1.1 dB. A four-note chord keeps the same level, L/R correlation
   (0.784) and mono loss (-0.50 dB). The audible change is expected to be small.
- Tests added: reference comparison over all 360 angles, mirror symmetry, and
   random speed switching (no jump in speed or heard delay).
- Limitations: rotor speed is held constant over the delay (under 0.5 degree).
    Drum paths are not patched (0.07 m radius). Reflections still use linear
    delay interpolation. Source radius and room images keep their existing,
    estimated values. No hardware recordings or listening test.
Drum paths still use the reception-time angle (0.07 m radius).
