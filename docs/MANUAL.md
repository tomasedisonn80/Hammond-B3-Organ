# Hammond B3 Organ: user manual

A modelled B-3 organ with AO-28 preamp, spring reverb and Leslie 122/147. It is
a software model built from published material; it uses no samples or
recordings, and it has not been calibrated against a particular instrument.
It is not affiliated with or endorsed by the Hammond or Leslie trademark owners.

## Install

Installers come from the "Release Packages" workflow. Unless a build was signed,
your system will warn you the first time.

| System | Do this | You get |
| --- | --- | --- |
| Windows 10 or later (x64) | Run `HammondB3-…-windows-x64-setup.exe`. For an unsigned build choose "More info", then "Run anyway". | VST3 in `C:\Program Files\Common Files\VST3`, the Studio app in the Start menu |
| macOS 13.3 or later | Open the `.pkg` for your processor (arm64 for Apple silicon, x86_64 for Intel). For an unsigned build, right-click and choose Open, or allow it under System Settings > Privacy & Security. | Audio Unit and VST3 in `/Library/Audio/Plug-Ins`, the Studio app in Applications |
| Linux (x64) | Unpack the `.tar.gz` and run `./install.sh` | VST3 in `~/.vst3`, the Studio app in `~/.local/bin` |

Restart your DAW and rescan plugins. Logic Pro and GarageBand use the Audio Unit;
other hosts use the VST3. The plugin is listed as an instrument.

To uninstall: on Windows use "Installed apps". On macOS delete
`HammondB3.vst3`, `HammondB3.component` and the Studio app. On Linux delete
`~/.vst3/HammondB3.vst3` and `~/.local/bin/hammond_b3_studio`.

## First sound

Start the Studio app, or add the plugin to an instrument track, and play on MIDI
channel 1. In the Studio app a connected MIDI keyboard is picked up
automatically. The computer keys `Z` to `M` and `Q` to `I` also play, and the
space bar switches the Leslie between slow and fast.

## The four pages

The ivory keys at the top right choose the page. The card at the top left shows
the preset in use, and the two black buttons beside it step through the factory
presets. Click the card for the whole list.

**Console.** The organ itself. Everything works with the mouse, and everything
moves when it is played or automated from elsewhere:

- **Drawbars**, left to right: upper A, upper B, pedals, lower A, lower B. Pull a
  knob, click anywhere along a bar, or roll the wheel over it. A set sounds when
  its preset key is down: A♯ (10) for set A, B (11) for set B.
- **Preset keys**, the twelve reversed-colour keys at the left of each manual.
  They lock down. The lowest one, Cancel, releases them.
- **Keys and pedals.** Click to play, and slide along to play each in turn.
- **Tablets** for vibrato on each manual and for percussion: on, soft, fast and
  third harmonic.
- **Scanner knob** (V1-V3, C1-C3). Click it to step, drag it, or click a mark.
- **Half-moon switch** for the Leslie: chorale, stop, tremolo.
- **Drive and Reverb** knobs and the **swell pedal**: drag up or down.
- **Start and Run** switches for the generator motor.

Percussion works as on a B-3: it sounds only on the upper manual's B bank,
triggers once per detached phrase (lift every key to recharge it), silences the
1' drawbar, lowers the drawbars slightly on Normal, is louder on Fast, and never
goes through the vibrato.

**Leslie.** The cabinet with its back off, and the rack that serves it. The horn
and drum turn at the speed you hear.

- **Microphones.** Drag them sideways to spread them, up or down to move them
  nearer or further. The Mic knobs do the same.
- **Lever**: chorale, stop, tremolo. Rise and Fall set how long the rotors take.
- **Cabinet** switch (in or bypassed), **122/147**, amplifier drive, and the
  balance between horn and drum.
- **Spring and room reverb**, **three-band EQ**, **limiter** and **output gain**,
  each with its own switch where it can be left out.

**Setup.** The back of the organ. The generator carries the tonewheel condition
(vintage, recapped, aged), leakage, ageing, noise floor, organ serial and the
motor switch. The AO-28 preamp carries its drive, its on/off and swell contour
switches. Below them are keyclick, tap loading, pedal sustain, tube oversampling
(higher costs more CPU), dry bypass and the keyboard split: drag the pointer
along the key scale to set the split note.

**Presets.** The 42 factory presets are typed in the book by category. Click a
line to load it. Your own are on the pad beside it, and the Save key adds the
sound you have now.

**This organ.** Four controls on the Setup page give the console its age:

- **Ageing** (default 25%) spreads the wheel levels, pickup-bus tone, pedal tone
  and hum mix away from factory values. The aged tonewheel condition widens the
  spread and the recapped one narrows it.
- **Generator motor** (default running). Switch it off and the tonewheels run
  down over about six seconds, falling in pitch and level. Switch it on again and
  they spin up in about six seconds, overshoot slightly and lock to the mains.
  Automate it from a host for the effect. While running, the drive has a very
  slight speed flutter.
- **Noise floor** (default 25%) sets mains hum, motor noise and preamp hiss. It
  starts when you play, stays for a few seconds after you stop and then fades to
  silence. At 0 there is none. At 100% it is 12 dB above the default.
- **Organ serial** (0 to 127) picks one individual instrument's tolerances. The
  same serial always sounds the same.

## MIDI

Channels, controller numbers, MIDI learn, user preset files and the Studio app's
command-line options are listed in [Playing the instrument](PLAYING.md).

## If something is wrong

- **No sound:** check the expression (swell) level, that at least one drawbar is
  out, and the MIDI channel. In the Studio app, `--list-devices` shows devices
  and `--audio-device NAME` picks one.
- **Crackles:** lower tube oversampling, or raise the DAW's buffer size.
- **Plugin not listed:** rescan. On macOS, restart the computer if Logic does not
  see a newly installed Audio Unit.
