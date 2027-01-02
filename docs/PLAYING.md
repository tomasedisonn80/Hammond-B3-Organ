# Playing the instrument

## MIDI channels
Channel 1 plays the upper manual, channel 2 the lower, channel 3 the pedals (notes 36-60).
In a DAW this applies to the first event input; the Lower and Pedals inputs are fixed.

## Controllers
| CC | Controls |
| --- | --- |
| 1, 64 | Leslie switch: below 64 slow, 64 and up fast. Neither brakes the rotors. |
| 11 | Expression |
| 12-20 | Drawbars of the channel's manual (12-13 for pedals on channel 3) |
| 80-83 | Percussion on, harmonic, volume, decay |
| 85-87 | Scanner mode, upper vibrato, lower vibrato |
| 88 | Leslie on |
| 91 | Spring reverb mix |
| 92 | Preamp drive |

## Presets, bypass and pedals
MIDI program change 1-42 loads the factory preset of the same number (programs 0-41 on the
wire). In the plugin the factory presets are also the host's preset list, and the host's
bypass button silences the organ. Turning the plugin off and on releases all held notes and
clears the reverb and Leslie tails.

The console page has the two pedal drawbars and the 25-note pedalboard under the manuals.

## Studio app (`hammond_b3_studio`)
A MIDI keyboard is picked up automatically when built with `HAMMOND_ENABLE_MIDI=ON`.
`--list-devices`, `--midi-port NAME` and `--audio-device NAME` choose hardware.
`--screenshot FILE.bmp` saves a picture and exits; add `--screen console|leslie|setup|presets` and `--retina` for twice the size.
F9 starts MIDI learn: move an on-screen control, then a hardware control.
F5 or "Save current" in the preset browser saves a user preset. The last sound is restored at start.

User presets are `.b3preset` files in the `HammondB3Organ/presets` folder of your
configuration directory (`HAMMOND_B3_DATA_DIR` overrides it). The studio app and the plugin share them.
