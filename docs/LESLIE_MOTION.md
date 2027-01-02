# Thread 06 handoff: Leslie rotor motion and Doppler

Branch `realism/06-leslie-motion`, based on main `762d082`.

1. Commits: the branch tip.
2. Added: `src/dsp/LeslieMotion.h`, `tests/test_leslie_motion.cpp`, this note and
   `06-leslie-motion-cabinet.patch`.
3. Modified: none. `LeslieCabinet.h` belongs to thread 05.
4. Problem reproduced: the cabinet computes delay, beam and louvre angle from the
   rotor angle at reception time. Over the paths tested the angle is wrong by up
   to 42.6 degrees.
5. Root cause: no retarded-time solve.
6. Solution: `dsp::emission()` gives the emission-time angle, distance, delay and
   moving-source gain for the source or any mirrored image. One Newton step,
   three square roots, no trigonometry, no allocation.
7. Measured against an 80-step bisection: delay error 0.14 us, angle error
   0.008 degrees, gain error 0.0005. With the patch applied, a 2 kHz tone on
   tremolo swings 1925.0-2064.9 Hz (1925.4-2062.8 before) and carrier sidebands
   move by up to 1.1 dB. A four-note chord keeps the same level, L/R correlation
   (0.784) and mono loss (-0.50 dB). The audible change is expected to be small.
8. Tests added: reference comparison over all 360 angles, mirror symmetry, and
   random speed switching (no jump in speed or heard delay).
9. Tests run: full Release CTest, 223/224 with and without the patch.
   `python_test_capture_cli_pipeline` also fails on unchanged main here.
   VST3 and sanitizer builds were not run.
10. Limitations: rotor speed is held constant over the delay (under 0.5 degree).
    Drum paths are not patched (0.07 m radius). Reflections still use linear
    delay interpolation. Source radius and room images keep their existing,
    estimated values. No hardware recordings or listening test.
11. Integration (thread 05 / manager): apply the patch, or call `emission()` from
    the new geometry. It feeds the horn direct path, wall, second-order and room
    images; shelf taps follow the direct path.
12. Performance: about +3 points of one core with the patch on this cloud VM
    (28.4% to 31.4% for the whole ProductionEngine).
13. Compatibility: no parameters, state or identifiers change. Leslie output is
    not bit-identical once the patch is applied.
14. Remaining risk: the patch will conflict if thread 05 rewrites the image lists.
