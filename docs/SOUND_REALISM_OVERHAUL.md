# Sound realism overhaul

Fifteen workstreams on top of main `762d082`. No real B-3 or Leslie recordings
exist in this project, and nobody has judged the result by ear against
hardware. Nothing here shows that the instrument matches a physical one.

## Defects reproduced and corrected

| Defect | Cause | Correction |
|---|---|---|
| A swell pedal move acted early; a gesture inside one block was lost | The preamp was given the block's last pedal value | Pedal position is passed per sample |
| The VST3 motor switch did nothing | `generator_run` was not passed to the generator | Passed through; motor coasts down and restarts |
| VST3 automation applied the last point to the whole block | One value per block | Block is cut at automation points (ramps every 64 samples) |
| Notes stuck after changing the keyboard split | Split rewrote the note's input bus, part of its identity | Bus stays physical, the manual is a separate route |
| Notes stuck or lost across dry bypass | The dry and full generators did not share events | The idle generator follows all keys and controls |
| Cabinet wall reflections arrived before the direct sound | Image sources ignored where the panels are | Reflections sound only when they meet a panel |
| Leslie delay and beam used the angle at reception time | No retarded-time solve | Emission-time geometry (`docs/LESLIE_MOTION.md`) |
| Percussion key click ran through the vibrato scanner | Click was mixed into the drawbar bus | Separate click stem that joins after the scanner |
| Scanner kept turning with the motor off | Constant scanner speed | Scanner follows the generator shaft |
| Aliasing in the outer 4x filter (-49 dBc image) | Unsuitable coefficients | Replaced (about -120 dBc, calculated) |
| Four presets clipped with the limiter off | Levels matched on a held chord only | Output gain trimmed |

## Added

- Versioned per-wheel calibration format (`docs/GENERATOR_CALIBRATION.md`). No
  measured profile exists, and neither the app nor the plugin loads one yet.
- Named and documented gain constants (`docs/AO28_GAIN_STRUCTURE.md`).
- A 50-case render suite, measurement tools and a blind listening test
  (`docs/REALISM_VALIDATION.md`), and a recording protocol
  (`docs/HARDWARE_REFERENCE_ACQUISITION.md`).
- Seven effect-free reference presets in `examples/reference/`.
- A stress harness (`docs/performance/README.md`).

## Interfaces

`PhysicalSplitOptions` gained `expression_output`, `percussion_click_output`
and `shaft_speed_output`. `ProductionEngine::process_split_chain` takes the
matching optional spans, in that order, after the pedal thumps. All are
optional. `HostNoteEvent` gained `route`.

## Compatibility

Parameter identifiers, plugin identifiers, state format, preset names and
preset order are unchanged. Saved sessions load. Rotary sound, automated
renders, percussion with the scanner on and 4x oversampling differ from before.
There is no switch that restores the earlier Leslie model. To go back, build
`762d082`.

## Provisional or unchanged

- Leslie cabinet dimensions, the 8 cm edge fade, the louvre model and the room
  are estimates. Partly louvred walls are treated as solid reflectors.
- The modelled connector level for the service check is 1.03 V against a
  published 2 V. No gain was added; settling it needs a measurement of a real
  AO-28.
- Scanner component values, the horn's missing one-way delay and the 147 voicing
  are unchanged for lack of evidence.
- The generator filter grouping comes from third-party summaries.

## Performance

Measured with `test_stress_production --bench` on one shared 4-core cloud VM,
best of three runs each, every key and effect on, 2x oversampling, 128-frame
blocks, percent of one core:

| Rate | Before (`762d082`) | After |
|---|---|---|
| 44.1 kHz | 53 | 57 |
| 48 kHz | 57 | 62 |
| 88.2 kHz | 74 | 84 |
| 96 kHz | 80 | 89 |
| 192 kHz | 154 | 172 |

The increase is in the Leslie stage. This heavy sound has little headroom at
96 kHz on this machine and does not run at 192 kHz, before or after. These are
not measurements on an audio device.

## Rendered comparison

The 50-case suite against `762d082`: the dry and preamp-only renders match to
within 0.1 LU, and the complete instrument moves by -0.8 to +0.4 LU, which comes
from the Leslie. The only true peak above 0 dBFS is the dry bypass of the
maximum-polyphony case.

## Build, test and compare

    cmake --preset release && cmake --build --preset release --parallel 4
    ctest --preset release
    python3 tools/render_suite.py --baseline-ref 762d082

Native plugin: see `docs/BUILD.md`.

## Known limitations

- The VST3 dry bypass path ignores the motor switch and uses the profile
  pitches.
- A VST3 program change still applies at the start of the block.
- Drum paths use the reception-time angle.
- Not tried in a real DAW.
