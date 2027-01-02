# AO-28 and console gain structure

Where the electrical levels in the production chain come from, what has been
measured on the model, and what is still unknown. No hardware has been measured.
The conversion constants are in `src/dsp/GainStructure.h`.

## Units and conversions

| Point | Conversion | How it is known |
| --- | --- | --- |
| Tone generator to preamp | engine units (1.0 = digital full scale before output trim) | software convention |
| V4A grid | `0.01 * 10^(1.2 * ao28_drive)` V per unit | voicing choice |
| AO-28 circuit (swell, V4B, V3B, T3 primary) | volts | reconstruction from the factory schematic, checked against ngspice |
| Preamp output | primary volts scaled to a fixed 2.6 small-signal gain | voicing choice |
| Console connector (G-G) | `7.43..20` V per unit by `leslie_amp_drive`, 10 V at the default 0.3 | provisional |
| Leslie amplifier and crossover | volts, then scaled back to a fixed stage gain | reconstruction, checked against ngspice |

Both drive controls change how hard a circuit works and not, by themselves, the
level at its output: the preamp divides its drive out completely and the Leslie
stage makes up all but a deliberate `10^(0.52 * drive)`. Output gain and the
-7 dB trim come after all modelled distortion.

The chain is not electrically continuous at one point: the connector voltage is
not computed from the modelled T3 primary, because T3's ratio and source
impedance are unknown.

## Service check

Registration 888800000, middle C, swell fully open, percussion, vibrato, noise
and leakage off, default drives, 48 kHz (`test_ao28_gain`):

| Level | RMS |
| --- | --- |
| Preamp output | 0.103 units |
| V4A grid | 0.79 mV |
| T3 primary | 2.00 V |
| G-G connector | 1.03 V |

The published reference is at least 2 V at G-G (commonly 3 to 5 V), 5.8 dB above
the model. No gain was added:

- The source states no key, load, meter or mains condition.
- The 2.00 V at the T3 primary would need a transformer of 1:1 or better to give
  2 V at G-G. The 1.9:1 implied by the current 1.03 V is not a measurement either.
- The primary voltage itself follows `ao28_drive`, a voicing control that moves
  it over 24 dB, so the model cannot say which side of T3 is short.
- The connector range already tops out at the most the oversampled Leslie
  circuit takes without audible aliasing.

Settling it needs a technician to measure, on an identified AO-28 and Leslie 122,
the V4A grid, T3 primary and G-G voltages for this check with the cabinet
connected.

## Preamp behaviour (default drive, 48 kHz)

Swell, relative to fully open:

| Pedal | 0% | 25% | 50% | 75% | 100% |
| --- | --- | --- | --- | --- | --- |
| 100 Hz | -16.5 | -16.0 | -10.9 | -4.8 | 0 dB |
| 1 kHz | -32.3 | -21.3 | -11.3 | -4.8 | 0 dB |
| 5 kHz | -18.6 | -16.5 | -10.0 | -4.2 | 0 dB |

A 220 Hz tone has 0.04% THD at one note's level (0.04 units), 0.29% at a full
chord's (0.3) and 1.0% at 1.0 unit, where the gain is 0.03 dB down. The 700/900 Hz
difference tone is -70 dB at 0.02 units each and -52 dB at 0.15. Small-signal
gain is within 0.1 dB of 2.6 at every drive from 44.1 to 192 kHz, and returns
there after a dense overload.

Circuit accuracy against ngspice and aliasing are covered by `test_ao28_circuit`
and `test_leslie_circuit`. The V1 and V2 input stages and the percussion
amplifier's supply draw are not modelled.
