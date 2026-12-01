# Actual-host acceptance protocol

**A086, 1 December 2026 — proposed next gate; all host cases are not_run.**
No actual DAW, device, application, build or test execution occurred while
authoring this protocol. Follow [current readiness](READINESS.md) and its
source-bound [native admission](notes/A079.md). The retained
[validator log](reports/full-native-original.log) has 47 successes/zero failures,
nine unsupported-rate diagnostics and sixteen teardown messages; it establishes
no DAW result. The original full run remains 269/272.

## 1. Bind one host configuration

Before execution, fill a manifest: operator/date; DAW name, exact version/build;
OS version/build and architecture; repository commit plus overlay/tree identity;
loaded module path and SHA-256; complete bundle inventory/hashes; compiler/build
configuration; SDK version, root/submodule commits and
[lock](../../../data/dependencies/vst3-sdk-lock.json) hash. SDK 3.8.1 is pinned.
A079's Linux module is
`9cbd1b5b476126adee214aee334f1fd30993afc1cf62fa24e35c16992ad8a37f`;
recheck the actual loaded file, especially cached/duplicate installations.

Capture project rate, processing precision, actual/configured block sizes,
offline/realtime mode, automation interpolation/thinning/chase, transport,
suspend-on-silence, bus activation, channel routing, MIDI transformations and
monitoring/export settings. Name any existing driver/device used; this protocol
requires no additional hardware. Stage through the
[local-install guide](../../VST3_LOCAL_INSTALL.md); record the host's actual scan
configuration, since staging alone does not register a plugin.

## 2. Establish a bounded signal

For sounding checks, use a disposable project, initially muted monitoring,
float32 stereo at 48 kHz,
no effects/normalization, percussion Off, expression 0.125, one selected manual
bank's 8-foot drawbar at position 2, other drawbars/pedal mixtures zero. Use
short MIDI-60 notes and explicit releases. For isolated Pedals checks use
MIDI 48 with Mixture 1 at 1. Raise monitoring only after confirming finite output
and headroom; abort on nonfinite samples, clipping or an unexpected sustained
signal. These are test settings, not calibrated levels.

## 3. Discovery and controls

Scan, insert and process without opening an editor, then open generic controls.
Check `Hammond B3 Nominal`, unchanged class UUIDs and all **47** IDs, titles,
units, defaults, ranges and steps against the
[current controller contract](../../VST3_CONTROLLER.md). There is no custom
editor or standalone browser. Defaults have muted drawbars. Observe Upper/Lower/
Pedals event buses, no audio input and dry stereo output.

Exercise each parameter and capture normalized/plain values; include preset
Cancel, fixed selection and adjustable A/B. Distinguish accepted raw controller
cache values from effective processor routing: bank/preset writes do not
automatically rewrite each other's cache. Record any host-hidden descriptor.

## 4. CC11 routing and refusal

After initialization, exercise CC11 separately on buses **0–2** and channels
**0–15** (displayed MIDI channels 1–16), recording all 48 cells and delivered
normalized values. Every assignment targets shared expression **0x2000/8192**,
including across sounding divisions; none creates per-manual expression.
Document the host's CC-to-parameter conversion and routing rather than assuming
a universal raw-byte conversion or channel-to-manual convention.

With host MIDI-learn/remapping disabled or documented, send CC7, CC64 and pitch
bend: no plugin mapping is advertised. Where API traces are available, check
`kResultFalse` with unchanged output ID for other controller numbers, invalid
bus/channel and pre-initialize/post-terminate queries; successful CC11 returns
`kResultTrue`. Querying itself changes no controls or host notifications.
An inaccessible bus or absent mapping-query trace is blocked coverage, not
proof of refusal; identify host transforms separately.

## 5. Automation, ordering and echo

Use [current timeline rules](../../HOST_TIMELINE.md) and
[actual automation tests](../../../plugins/vst3/tests/test_native_automation.cpp).
Capture delivered queues/offsets when available, alongside intended lanes.
Test expression ramps between 0.125 and 0.25, explicit jumps, discrete
thresholds, absent/empty queues and equivalent schedules at two buffer sizes.

Check previous-sample anchoring, last same-offset point winning, and offset-`N`
points shaping the current ramp but applying once at the next boundary.
Zero-frame flushes consume offset-zero work once without elapsed time.
Restores precede carry/fresh automation; ascending parameter IDs precede notes;
carried notes precede fresh ties. Include simultaneous old-bank/preset commands:
higher preset IDs act last. Cancel survives absent queues; explicit same-value
bank selection reconnects.

Host-origin value reflection and component-state refresh emit no
`beginEdit/performEdit/endEdit`, restart notification or MIDI echo. Capture
available notification traces. UI movement/audio alone cannot prove hidden
callback ordering, exact sample offsets or absence of echo; retain those cases
as unobserved rather than treating the native harness as host execution.

## 6. State and sessions

Save a new project with distinct retained banks, expression, percussion/pedals,
fixed modes and a cancelled manual. Close/reopen it; compare complete controls,
hidden fixed/bank memory, routes and automation after allowing processing to
commit. Also save/reopen while stopped and after an accepted pending load:
the newest accepted state must remain saveable before audio acknowledgment.

Open an existing session with its producer/module identity retained. Exercise
literal B3CONTROLS1/2/3 fixtures through an available supported host state path,
separately from historical-session compatibility. Follow
[current migration rules](../../CONTROL_STATE_FORMAT.md): legacy fixed modes
become None; v1 supplies default percussion; v1/v2 mute pedals; writing uses
B3CONTROLS4. If no state-import path or old session exists, record that gap.
Malformed/truncated/unknown state must fail without partial controls.
Saved controls contain no held notes, contacts, phases or percussion history.

## 7. Lifecycle, ownership and evidence

Run two differently configured instances; edits, reload and removal of one must
leave the other independent. Exercise released-note and held-note suspend/resume,
generic-editor closure, transport seek/loop and stopped changes among
44.1/48/96 kHz. Record host recreation and injected releases. Within a retained
instance, positive silent/disconnected processing advances sources; absent
callbacks freeze time. Fresh construction starts a new epoch. Listening cannot
establish private phase history.

Where delivered events are observable, overlap identical pitches across channels
and divisions, release one owner then the last, and test repeated identified
versus anonymous FIFO presses. Follow the
[behavior fixtures](../../../plugins/vst3/tests/test_native_behavior.cpp);
Cancel/restoration do not discard owners. Record host note chasing separately.

Retain hashed projects, state payloads, routing screenshots, event/parameter/
lifecycle traces, finite stereo exports and original failures/crash logs.
Grade each case pass/fail/blocked/not_run with expected versus observed behavior
and exact inputs. Pass requires evidence for that named configuration; missing
observability cannot close a case. Preserve first failures before changes.
Root reviews results against [READINESS](READINESS.md). This gate establishes
no device deadlines, physical fidelity, volume/drawbar calibration, signing,
rights clearance or full-product completion.

