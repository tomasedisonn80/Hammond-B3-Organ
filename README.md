# Hammond B-3 Organ

A physical model of the Hammond B-3 and Leslie speaker, written in C++. It runs as a VST3, an Audio Unit or a standalone app on Windows, macOS and Linux, and uses no samples.

![The console page: two manuals, drawbars, pedals, percussion and vibrato tablets](docs/images/console.jpg)

The sound starts with 91 tonewheels that turn all the time, geared like the real generator. Every key closes nine contacts one after another, and that is where the key click comes from. The signal passes the scanner vibrato, picks up the percussion, and goes through the AO-28 preamp and swell pedal into a Leslie 122 or 147 with its own tube amplifier, crossover, horn and drum.

![The Leslie page: open cabinet, two microphones and the effects rack](docs/images/leslie.jpg)

The rotors on screen turn at the speed you hear. Drag the microphones to move them around the cabinet.

| ![The preset book](docs/images/presets.jpg) | ![The setup page: tone generator and preamp](docs/images/setup.jpg) |
| --- | --- |
| 42 factory presets, and a pad for your own | Tonewheel wear, leakage, key click, preamp and keyboard split |

## Install

The [Release Packages](https://github.com/tomasedisonn80/Hammond-B3-Organ/actions/workflows/release-packages.yml) workflow builds installers for all three systems. Run the one for yours and rescan plugins in your DAW. The installers are not signed yet, so Windows and macOS will ask before opening them; the [manual](docs/MANUAL.md) shows what to click.

## Play

Send MIDI channel 1 to the upper manual, 2 to the lower and 3 to the pedals. With a single keyboard, turn on the split on the setup page.

| Control | Does |
| --- | --- |
| CC 1, CC 64 | Leslie slow or fast |
| CC 11 | Swell pedal |
| CC 12–20 | Drawbars |
| CC 80–83 | Percussion |
| CC 85–87 | Vibrato |

The [playing guide](docs/PLAYING.md) has the full list and explains MIDI learn.

## Build

You need CMake 3.25 or newer, Python 3.10 or newer and a C++20 compiler.

```sh
python3 tools/acquire_vst3_sdk.py --destination ../vst3sdk
cmake -S . -B ../build-organ -DCMAKE_BUILD_TYPE=Release \
  -DHAMMOND_BUILD_VST3=ON -DHAMMOND_VST3_SDK_ROOT="$PWD/../vst3sdk"
cmake --build ../build-organ --config Release --parallel
ctest --test-dir ../build-organ -C Release --output-on-failure
```

[Building](docs/BUILD.md) covers the standalone app, live MIDI and packaging.

## Status

The model follows published circuits and measurements. It has not been matched to recordings of one particular organ. The [sound report](docs/SOUND_REALISM_OVERHAUL.md) says what was checked and how.

Hammond and Leslie are trademarks of their owners, who are not involved in this project. Third-party code and fonts are listed in the [notices](THIRD_PARTY_NOTICES.md). The project itself has no license yet.
