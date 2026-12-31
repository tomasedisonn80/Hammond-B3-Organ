# Playing the instrument

## MIDI channels
Channel 1 plays the upper manual, channel 2 the lower, channel 3 the pedals (notes 36-60).
In a DAW this applies to the first event input; the Lower and Pedals inputs are fixed.

## Controllers
| CC | Controls |
| --- | --- |
| 1, 64 | Leslie speed |
| 11 | Expression |
| 12-20 | Drawbars of the channel's manual (12-13 for pedals on channel 3) |
| 80-83 | Percussion on, harmonic, volume, decay |
| 85-87 | Scanner mode, upper vibrato, lower vibrato |
| 88 | Leslie on |
| 91 | Spring reverb mix |
| 92 | Preamp drive |

## Studio app (`hammond_b3_studio`)
A MIDI keyboard is picked up automatically when built with `HAMMOND_ENABLE_MIDI=ON`.
`--list-devices`, `--midi-port NAME` and `--audio-device NAME` choose hardware.
F9 starts MIDI learn: move an on-screen control, then a hardware control.
F5 or "Save current" in the preset browser saves a user preset. The last sound is restored at start.

User presets are `.b3preset` files in the `HammondB3Organ/presets` folder of your
configuration directory (`HAMMOND_B3_DATA_DIR` overrides it). The studio app and the plugin share them.
