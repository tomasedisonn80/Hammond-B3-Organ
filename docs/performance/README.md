# Performance and stress harness

`tests/test_stress_production.cpp` drives `ProductionEngine` with every manual
key, every pedal and every effect on.

```sh
cmake --preset release && cmake --build --preset release --parallel 4
./build-release/test_stress_production              # short pass/fail (also in CTest)
./build-release/test_stress_production --soak 600   # 600 s of audio, randomized
./build-release/test_stress_production --bench > after.csv
```

Run `--bench` on an otherwise idle machine and compare it with a baseline from
the same machine. The pass/fail runs check for non-finite samples, limiter
overshoot, C++ allocations in the callback, and a silent tail after release.
They do not see `malloc` or locks, and they never assert on timing.

## Baseline: main 762d082

`baseline-762d082.csv`: 4-core cloud VM (Intel Xeon 2.30 GHz), GCC 13.3,
Release, one run. These are not measurements of a physical audio device.
`load_percent` is mean callback time over block duration, on one core.

Heavy sound, 2x oversampling, 128-frame blocks:

| Rate | Load | p99 | Overruns |
|---|---|---|---|
| 44.1 kHz | 38% | 1.24 ms of 2.90 | 0 / 345 |
| 48 kHz | 41% | 1.21 ms of 2.67 | 0 / 376 |
| 88.2 kHz | 54% | 0.88 ms of 1.45 | 0 / 690 |
| 96 kHz | 69% | 1.38 ms of 1.33 | 19 / 751 |
| 192 kHz | 112% | 0.83 ms of 0.67 | 1489 / 1501 |

- 192 kHz does not run in real time with this sound on this VM.
- 1-frame blocks cost 83-92% at 44.1/48 kHz and over 100% from 88.2 kHz.
  The cause of the per-block overhead has not been profiled.
- Stage cost at 48 kHz (all on 37%): without Leslie 19%, without preamp 29%,
  dry bypass 7%. Scanner, spring, room and EQ are under 4 points each.
- 4x oversampling: 55% at 48 kHz.
- Factory presets at 48 kHz: 31-43%, except presets 21 (17%) and 41 (6%).
- Instruction counts (callgrind, short run): `LeslieCircuit::step` 16%,
  `Engine::process_split` 13%, `TonewheelBank::process_frame_physical` 8%,
  `dsp::eliminate<10>` 8%, `ScannerLineFoh::process_frame` 8%.
- Memory: 12.0 MB allocated by construction and prepare; peak RSS 29 MB.
