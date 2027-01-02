# Reference setups

Settings for judging the modeled instrument without produced effects: no spring,
room or EQ, limiter off, expression fully open. To use one in the app or plugin,
copy it into the `presets` folder of the user data directory.

Dry AO-28 preamp output, Leslie 122 clean and driven, Leslie 147, scanner C3,
percussion, and the tone generator alone (preamp bypassed, no key click).

Regenerate with `hammond_preset_levels --write-reference examples/reference`.
Their drive, microphone and gain values are creative choices, not measurements
of a particular organ or cabinet.

`hammond_preset_levels <profile.b3p>` prints peak, true peak, RMS, loudness,
crest factor, limiter reduction, correlation and mono-sum change for every
factory preset.
