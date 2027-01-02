# Generator calibration, version 1

One text file describes one tone generator. Parse it with
`parse_generator_calibration` on a control thread, then install it while audio is
stopped with `Engine::set_generator_calibration`. Anything a file leaves out keeps
the built-in model. No measured profile ships with the project.

```
b3-generator-calibration 1
provenance measured          # measured|circuit|manufacturer|software|estimate|creative
source instrument, date and method
wheel 46 level_db -1.5       # relative to the built-in level, -24..12
wheel 46 harmonic 2 0.01 90  # harmonic 2..8, amplitude 0..1, phase in degrees
wheel 46 hz 440.0            # record only; within 1 % of the gear frequency
wheel 46 runout 0.016 0.010  # AM depth, PM depth in radians, 0..0.25
leak 46 58 0.01              # source wheel, destination wheel, gain
```

Any `harmonic` line replaces all built-in harmonics of that wheel. `hz` does not
retune synthesis, because every wheel is geared to the same shaft. `leak` lines
are stored only: pass them to `SourceLeakage::prepare` and
`Engine::set_source_leakage`. They add to the built-in crosstalk, so set
`leakage_level` to 0 when a measured matrix already includes it.

## Filter network boundaries

Third-party summaries of the service data (not checked against the original
manual) give: wheels 1-43 shunted by resistance wire, 44-48 transformer without
capacitor, 49-54 with 0.255 uF, 55-91 with 0.105 uF. See
[stefanv.com](https://www.stefanv.com/electronics/hammond_tonewheel_capacitors.html)
and [b3world.com](https://b3world.com/hammond-technical-information.html).
The model filters wheels 49-91 as one family with Q = 2, which is an estimate,
and does not model the transformer-only group.
