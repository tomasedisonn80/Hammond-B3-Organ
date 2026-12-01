# Native standalone application

`hammond_standalone` is an optional SDL2 developer pre-alpha instrument around
the existing nominal dry Engine, with optional explicitly enabled RtMidi input.
Its native GUI includes a named Registration/Performance library. The
[interface runbook](INTERFACE_RUNBOOK.md) gives current Play/Rotary/Service,
Flat, focus and read-only inspection workflows. The
[preset runbook](PRESET_RUNBOOK.md) gives build, registration and state procedures,
and the [MIDI/UI runbook](MIDI_UI_RUNBOOK.md) retains the controller map,
platform prerequisites and bounded replay procedure. The sibling
[installation guide](STANDALONE_INSTALL.md) and [model guide](STANDALONE_MODEL.md)
describe relocation and musical limits. The application entry point is
[`main.cpp`](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/apps/standalone/main.cpp); its audio, UI and file boundaries are
[`Session`](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_SESSION.md), [`AudioDevice`](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_AUDIO.md),
[`UiModel`](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_UI.md), and the existing
[`B3CONTROLS` format](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/CONTROL_STATE_FORMAT.md). Scanner, AO-28, Leslie, physical
expression, hardware latency and native accessibility remain separate gates.

This guide describes the standalone GUI. The separate VST3 module exposes
[generic host parameter controls](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/VST3_CONTROLLER.md),
with no custom editor; it does not embed this SDL window or named-library browser.

## Build and launch

The ordinary SDK-free build remains available. Acquire and verify the exact
external SDL2 source using [the dependency instructions](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_DEPENDENCY.md),
then configure from the repository root:

```sh
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release \
  -DHAMMOND_BUILD_STANDALONE=ON -DHAMMOND_SDL2_ROOT=/absolute/path/to/SDL2
cmake --build build-native --config Release --target hammond_standalone --parallel 3
build-native/apps/standalone/hammond_standalone --help
build-native/apps/standalone/hammond_standalone --list-audio
build-native/apps/standalone/hammond_standalone
```

The executable paths above use a single-configuration generator. For a
multi-configuration generator, use `apps/standalone/Release/` beneath the build
directory; Windows also adds the `.exe` suffix.

Physical MIDI is independently **OFF by default**. After explicit acquisition
and verification of the pinned RtMidi 6.0.0 checkout, add
`-DHAMMOND_ENABLE_MIDI=ON -DHAMMOND_RTMIDI_ROOT=/absolute/path/to/rtmidi-6.0.0`
to the native configure command. CMake verifies the local source and prepares
the reviewed copy; it does not download dependencies. The
[runbook prerequisites](MIDI_UI_RUNBOOK.md#prerequisites-and-platform-backends)
identify the selected native APIs and platform requirements. The SDL-only app
still supports keyboard/pointer playing and synthetic MIDI replay.

The native target embeds the same compiled nominal profile. The generated
header retains the historical `hammond::vst3::kEmbeddedProfileText` namespace;
loading it through `load_runtime_profile(std::istream&, ...)` requires no VST3
SDK. The native text uses the [embedded font atlases](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_FONTS.md).

| Option | Exact behavior |
| --- | --- |
| `--help` | Prints usage without initializing SDL. |
| `--list-audio` | Initializes the selected SDL audio driver, prints its actual output names, and exits without a window. |
| `--list-midi` | Prints the compiled MIDI backend and exact input names without initializing SDL. Enumeration failure or a disabled backend returns 1. A successful empty list returns 0. Mutually exclusive with `--list-audio`. |
| `--midi-port NAME` | Requests one exact, unambiguous input name. Omission selects no MIDI input. Startup open failure returns 1. |
| `--midi-upper-channel N`, `--midi-lower-channel N`, `--midi-pedal-channel N` | Select distinct one-based wire channels 1–16; defaults are upper 1, lower 2 and pedals 3. |
| `--expression-min N`, `--expression-max N`, `--expression-invert` | Configure CC11 endpoints and direction; defaults are 0, 127 and Normal. Require `0 <= minimum < maximum <= 127`. These are adapter settings, not saved musical controls. |
| `--device NAME` | Requests that exact output name. Omission selects SDL's default output. |
| `--sample-rate N` | Accepts 44100, 48000, or 96000; default 48000 Hz. |
| `--buffer-frames N` | Accepts 128, 256, 512, 1024, or 2048; default 512. |
| `--state PATH` | Selects the musical file used at startup and by Save/Load. |
| `--library DIR` | Selects the named library root. A relative path resolves against the launch working directory; omission uses the SDL preference directory's `registrations` child, independently of `--state`. Startup does not scan or recall the library. |
| `--width N` | Initial logical width, 960 through 8192; default 1280. |
| `--height N` | Initial logical height, 700 through 8192; default 900. |
| `--workspace NAME` | Initial `play`, `rotary` or `service` workspace; default `play`. This is transient presentation state. |
| `--flat` | Start in Flat presentation; default is dimensional. Musical controls are unchanged. |
| `--smoke-ms N` | Runs the actual window and device for a bounded 250 through 10000 ms smoke interval. |
| `--input-script PATH` | Reads a bounded `B3UIREPLAY1` event script, runs the ordinary application handlers and stops after delivery, duration and command acknowledgment. Mutually exclusive with `--smoke-ms`. |
| `--midi-script PATH` | Reads bounded synthetic `B3MIDIREPLAY1` input. Starts disconnected and never opens a native MIDI device. Excludes `--midi-port`, `--list-midi` and `--smoke-ms`; paired UI/MIDI scripts require equal declared durations. |
| `--screenshot PATH` | Writes one BMP from the rendered backbuffer before `SDL_RenderPresent`. |
| `--diagnostics PATH` | Writes copied JSON diagnostics after joining and closing the device. |

Options with values require separate arguments; unknown options, duplicates,
partial integers and out-of-range values return 2. Fatal startup/shutdown and
requested smoke/replay failures return 1. Interactive dialogs can retain a
visible recoverable error without terminating the process; inspect the copied
diagnostic error count as well as the eventual exit status.
State, both script inputs and requested output files must be distinct. An ordinary interactive run
writes requested diagnostics when it closes. A screenshot without smoke is
taken from its first complete frame; it does not close the application.
With an input script, capture occurs at successful replay completion before
automatic shutdown cleanup, so a deliberately held final note can be shown.

## Scripted interaction and observations

The [input format](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_INPUT_REPLAY.md) admits at most 256 ordered actions
and a declared duration from 250 to 10000 milliseconds. Parsing completes before
state-directory selection, audio opening or output writes. Missing or malformed
input returns 1; combining replay with smoke returns 2. Script input participates
in the same alias preflight as state, screenshot and diagnostics. A replay
injects its own events and never adds the automatic smoke note.

Events enter the actual SDL queue and ordinary keyboard/pointer/modal handlers.
Consumed-prefix markers preserve geometry ordering around real window resizes;
each main-loop poll remains bounded to 256 events. The final marker establishes
queue delivery. Successful completion also requires the declared wall time,
coherent acknowledgment of all accepted commands, completed Save, a running
device and fault-free joined shutdown. A two-second bounded drain follows the
declared duration; interruption or a missed gate returns 1.

Only a requested UI script adds a `replay` object to schema-3 diagnostics. It retains
delivery/completion, accepted note-command counts, successful device starts, the
last submitted sequence, the snapshot before shutdown and up to 512 changed
musical observations with elapsed wall time. Each observation contains absolute
manual MIDI notes, one-based pedal IDs, copied controls and sequence markers.
Preparation defaults are excluded until the explicit startup/reopen control
restore has been acknowledged. Observation overflow fails the run visibly.
These observations can miss short states between reads and do not measure
sample-accurate input latency or audibility. Accepted posts and observed holds
remain distinct facts.

Synthetic MIDI uses the separate
[`B3MIDIREPLAY1` format](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/MIDI_REPLAY.md), at most 2048 records and a
250–10000 ms duration. `connect`, `disconnect`, raw `bytes` and `fault backend`
records exercise the ordinary inbox, decoder, control bridge and retirement
path without a physical MIDI callback. The main loop offers at most 512 due
records and drains at most 32 packets per turn. An optional `midi_replay`
diagnostics object records delivery, packet dispositions, explicit epochs,
faults, final acknowledgment and the musical snapshot before shutdown. MIDI
replay expands the shared observation bound to 8704; UI-only replay keeps 512.
Successful completion additionally requires an empty inbox and no pending
connection or retirement. The runbook includes a complete bounded example and
its expected counters. Script milliseconds and receipt nanoseconds are not
sample offsets or measured controller latency.

A held final script state is legal. The pre-shutdown snapshot and accepted-note
counts are frozen before automatic close cleanup; final top-level Session data
describe joined shutdown with all notes released. An immediately queued scoped
cleanup command may be discarded by `Session::stop`; that lifecycle count is
not itself a lost scripted note. The [independent workflows](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_WORKFLOWS.md)
check the original note identity, modal release, Save/Load, selected versus
edited banks, Cancel, Panic and actual device reopen through these interfaces.

Windows uses `wmain` and `tools/CliArguments.h` for validated UTF-16 to UTF-8
arguments and native filesystem paths. MinGW needs the target's `-municode`
link option. POSIX paths retain native bytes. This implementation choice is
not a claim of an executed Windows or macOS build.

## Playing and editing

The resizable window starts at **1280 × 900 logical units**, has a minimum of
**960 × 700**, and limits each dimension to 8192. The drawing scale comes from
the actual drawable size; pointer input and the model use window coordinates.
Both the renderer and input use the same `UiLayout` control regions and playing
key quadrilaterals. Dimensional manuals have sloped sides and front faces;
Flat uses rectangular playing keys with the same semantic note identities.

| Input | Behavior |
| --- | --- |
| `A W S E D F T G Y H U J K O L P ;` | Seventeen chromatic positions, C through E, using physical scancodes. |
| `F1`, `F2`, `F3` | Select upper manual, lower manual, or pedals for new computer-key presses. |
| `F4`, `F5`, `F6` | Select Play, Rotary or Service. Computer-piano playing remains available in each workspace. |
| `F7` | Toggle Dimensional/Flat presentation without changing musical controls. |
| `[` / `]` | Move the computer keyboard octave within the model's limits. |
| `Tab` / `Shift+Tab` | Traverse 71 visible stops in Play, including three roving keyboard groups; traverse ten common controls in Rotary/Service. |
| Arrow keys, `Home`, `End` | Adjust the focused drawbar/expression or move the focused playing key. |
| `Space` | Activate a button, or hold the focused manual/pedal key until release. |
| `Enter` | Activate a focused button. |
| `Escape` | Release UI notes outside the Registration library. In that browser, close the panel while preserving held owners until their real releases. |
| `Ctrl+S`, `Ctrl+O`, `Ctrl+,` | Save, Load, Audio settings. Command is also accepted. |
| `Ctrl+M` | Open MIDI settings. Command is also accepted. |
| `Ctrl+R` | Open the Registration library from the instrument or Help. Command is also accepted. |
| `Shift+/` | Open Help. |

Note release always reaches `UiModel` before modifier, focus or modal gates.
Changing target, octave or focus cannot retarget an existing note's release.
Workspace, Flat and resize changes also preserve the original release owner.
Each workspace remembers its non-tab focus; hidden Play controls reject new
pointer, Space and arrow activation in Rotary/Service. Changing presentation
closes a parameter drag and suppresses further moves until its original release.
Pointer playing requests OS capture; a failed request immediately delivers
`CaptureLost`. Release outside the window, window deactivation/minimization,
lost capture and shutdown release the model's UI ownership safely. Outside the
Registration library, Escape is a scoped UI release; the visible Panic control
releases every owner.

Core and `UiModel` defaults remain muted. This application explicitly posts a
**proposed audition registration** after device preparation: upper B
`888000000`, lower B `008000000`, and pedal mixtures `80`. It leaves the two A
banks muted and retains the existing default expression/percussion controls.
This is a convenience for the nominal model, not a factory preset or a change
to saved-state defaults. An existing valid state replaces that proposal.

The current Play view uses walnut decoration, dark panels, brass headings,
adjacent drawbar racks and stacked manuals. At widths of at least 1400 logical
units it also shows the source-art cabinet and an explicit unavailable-sound
status card. The source is the atlas cover/page 409 generated concept, retained
with [provenance](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/design/atlas-reference.json). Only admitted cabinet/wood crops
are decorative; all keys, controls, values and focus states remain dynamic.
The source's inaccurate legends and key counts do not override the correct
61+61 manuals, 25 pedals or actual control semantics. The
[current standalone browser gallery](https://github.com/tomasedisonn80/Hammond-B3-Organ#actual-standalone-registration-browser)
retains actual canonical, minimum and Flat browser views and closed-instrument
comparisons, with source/executable/input identities. The
[earlier Play/Rotary/Service gallery](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/examples/demos/standalone-interface-preview-v1/README.md)
retains its own dated observations and remaining reference differences. A source image is not a runtime screenshot or a verified
one-to-one appearance result.

The layout keeps 68 ordinary controls, including 24 reversed preset keys, plus
147 playing keys. Play exposes the performance body; Rotary exposes cabinet
reference facts and Service exposes six copied-state cards. Both inspection
bodies are read-only. Their current/retained/stopped/unprepared/unavailable
captions, availability/evidence labels and pending/applied distinction are
explained in the [interface guide](INTERFACE_RUNBOOK.md#read-service-and-rotary-correctly).
Neither workspace adds physical telemetry or connects scanner/AO-28/Leslie audio.

## Named Registration and Performance library

Press **Ctrl+R / Command+R** from the instrument or from **Help**; Help lists the
shortcut. This first developer pre-alpha increment uses that entry point and a
separate modal. The planned header name/previous/next controls are deferred;
the instrument still has 68 ordinary controls, 71 Play Tab stops and ten common
Rotary/Service stops. The browser adds its own seven stops below. The
[session scope](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/development/2026-12-01-prealpha/SCOPE.md)
records this boundary against the older full browser/header design.

### Choose and identify the library folder

Use `--library DIR` for a specific flat directory. The application resolves
relative arguments from the invocation's working directory, resolves existing
ancestors and retains that absolute root for the process. Existing symlink
ancestors may resolve to a directory; a root that is a file is invalid. Without
the option, the root is `registrations` under
`SDL_GetPrefPath("B3Workshop", "HammondStandalone")`, even when `--state` selects
a file elsewhere. A resolution failure is shown as Unavailable; there is no
fallback to another destination.

The **Library folder:** line shows the resolved root. Printable ASCII paths
remain literal. Paths containing unsupported or control bytes use a labeled
`[escaped bytes]` representation: those bytes appear as `\xHH`, and literal
backslashes are doubled within that representation. This changes only the label,
not the path used for files. Long lines visibly ellipsize; display input/output
above 32,768 bytes reports **Path too long to display; see diagnostics**. The
complete resolved path remains in diagnostic `library.root`.

Startup resolves the root but does not scan it, select a named entry, recall
one or create the library directory. **Opening** and **Refresh** request scans;
there is no background watcher. A missing directory is an empty library and is
left absent until an explicit Save new. Save new may create that one directory
when its parent already exists; create missing parents yourself. A successful
save refreshes and selects its new entry. Neither Close nor exit initiates a save.

### Preview, Recall and Save new

First opening focuses **List**. Tab/Shift+Tab wraps through these seven stops;
disabled actions stay focusable so their reason remains available. The initial
Save scope is **Registration**. Reopening retains the last browser focus, draft
name and save scope.

| Stop | Operation |
| ---: | --- |
| 1. List | Click a row or use Up/Down, Home/End, or PageUp/PageDown to select a preview; pages move by eight rows. Enter, Space and double-click do not recall. Wheel/scrollbar movement scrolls without changing selection. |
| 2. Name | Edit the name for a new file. Left/Right/Home/End move the caret; Shift extends selection; Backspace/Delete erase; Ctrl/Command+A selects all and Ctrl/Command+V pastes. Enter does not save. |
| 3. Save scope | Choose Registration or Performance with Left/Right or Home/End; Enter/Space toggles. This affects only the new-save form, not the selected file's scope. |
| 4. Save new | Explicitly request a new file containing acknowledged current controls. |
| 5. Recall | Explicitly apply the selected entry's declared scope. |
| 6. Refresh | Rescan the fixed root and retain the selected filename when it still exists. |
| 7. Close | Close the panel and restore the prior visible instrument focus, or Help if that focus is unavailable. Escape also closes. |

To save, open the browser, enter a name, choose the scope and activate **Save
new**. Read its outcome before treating the file as saved. To recall, select a
row, inspect its preview and activate **Recall** separately. Selection, scope
editing, Refresh and Close send no sound-control command. Only one named save
or recall can be pending; selection and Close remain usable. Closing hides an
accepted operation without cancelling or retrying it.

| Scope and filename | Explicit Recall behavior |
| --- | --- |
| **Registration**; `Sunday warm.b3registration` | Restore all four manual drawbar banks, both pedal mixtures, remembered banks, route-enable bits, retained fixed registrations and percussion settings. Preserve the **latest desired current expression**, including an already pending UI or MIDI CC11 edit at the moment of Recall. |
| **Performance — current controls**; `Sunday warm.b3performance` | Restore the same controls **and the saved expression**. |

The preview shows the complete selected name, scope, four drawbar strings,
route/fixed/remembered-bank details, pedals, percussion and expression treatment.
A Registration Recall can immediately change sounding routes and controls;
its expression rule does not make it a silent preparation action. Neither scope
stores held notes or ownership, source/contact/percussion histories, devices,
MIDI routing/calibration, editor/focus/workspace, specimen profiles or
scanner/rotary/microphone settings. Performance means the existing current
controls, not a complete physical-organ setup.

**Names are literal portable ASCII, 1–48 bytes**: letters and digits, with
spaces, hyphens and underscores allowed internally; the first and last
characters must be letters or digits. Whole stems `CON`, `PRN`, `AUX`, `NUL`,
`COM1`–`COM9` and `LPT1`–`LPT9` are reserved regardless of case. The editing
draft may temporarily be empty, have leading/trailing spaces or equal a reserved
stem, but Save new remains unavailable until the complete name is valid. Invalid
bytes or a typed/pasted replacement that would exceed 48 bytes reject the whole
edit and preserve the draft and selection; nothing is trimmed or truncated.

Save new is **create-only**. Existing names in the same scope collide even if
their case differs; choose a different name. The same name may exist once in
each scope. There is no overwrite, rename, delete or import action in the
browser. Each file contains ordinary `B3CONTROLS4` bytes, including expression;
named Registration Recall ignores that stored expression. The exact
case-sensitive suffix declares library scope. Recognized older version
1–3 payloads retain their existing reader migrations and are not rewritten by
reading. Ordinary `.b3controls` files are not library entries.

Scans are nonrecursive and bounded to 128 recognized-suffix candidates and
512 total directory items. Invalid names count toward capacity but are omitted
with a warning; valid names with invalid/unreadable payloads or nonregular files
remain disabled rows. Case-equivalent names in one scope are ambiguous and
disabled. Incomplete scans retain stale rows and disable Recall/Save new until
a successful Refresh. Recall rereads the selected file: **Entry changed; review
and Recall again** means the new preview must be reviewed before another
explicit Recall. No other row is substituted automatically.

### Read preview, current reference and operation separately

The selected preview, the **Current** named reference and the operation's target
are independent. Selecting another row does not change the current reference or
retarget work already requested. A matching filename also does not prove that
newly read contents were recalled.

| Feedback | Meaning and next action |
| --- | --- |
| Selected — not recalled / Selected preview — Recall to apply | Inspecting saved values; no application acknowledgment is implied. |
| Pending recall / Pending save | A request is still in progress. Queue acceptance alone is not Applied or Saved. |
| Applied | A fresh coherent audio observation proved the requested controls and their original submission identity. |
| Saved / current | The acknowledged copy was committed as a new file; saving did not run Recall. |
| Saved with warning | The file was committed, followed by a cleanup/refresh problem. Inspect the reason and file; do not assume nothing was saved or blindly retry. |
| Modified / Controls pending | Modified compares acknowledged controls with the current named reference. Expression-only changes modify Performance, but not Registration. Pending desired controls are a separate indication. |
| Source missing | The current reference's file disappeared; its established controls and reference are retained. |
| Recall failed / Save failed / Request refused | Read the reason, correct it and make a new explicit request. The previous current reference remains; no rollback or retry is invented. |
| Recall unconfirmed / Recall superseded | The original intention was not confirmed, including a deadline expiry or resolved-control mismatch, or newer desired controls superseded the request. Inspect the reason. Unconfirmed does not prove that queued controls never reached audio; a later observation does not turn the terminal receipt into Applied. |
| Save superseded | A newer control intention replaced the one being saved; the uncommitted save does not proceed. The draft remains. |
| Save cancelled | The acknowledgment basis or prepared audio became unavailable, or acknowledgment timed out before commit. The draft remains for an explicit retry. |

**No Audio — Start audio to recall** means named Recall is unavailable; it does
not queue a recall for restart. Save new additionally needs a complete catalog,
a valid unused name and a coherent acknowledged control copy. The initial/default
display, an accepted pre-Start restore or the absence of a Pending label supplies
no proof. Startup/restart controls need their own fresh post-Start acknowledgment;
a stopped legacy Load stays unresolved until explicitly started and acknowledged.
A previously proved unchanged copy can be saved after audio stops if it remains
prepared and a fresh read succeeds. The displayed Save availability is advisory:
the application checks the receipt again immediately before create-only commit.

### Held input and legacy Save/Load

Opening/closing this browser, previewing, refreshing and pressing Escape preserve
existing computer-key, Space-audition, pointer-note and MIDI owners until their
real releases. An active parameter drag ends at its last value. A held pointer
note does not glissando while browsing, and a press held through Close does not
become a new instrument action. Name typing cannot play notes. Repeat events
cannot activate buttons or adopt keys held before opening; list/caret/deletion
repeat is admitted only after a fresh press in that browser context. MIDI notes
and controls continue. F7 can toggle Flat without closing the browser.
Real focus loss, capture loss, Panic, device failure and shutdown retain their
ordinary release rules. Opening Help first still follows Help's release rule;
use Ctrl/Command+R directly to preserve an already held UI note.

Legacy **SAVE/LOAD and Ctrl/Command+S/O** continue to use `--state` outside the
browser. While the browser is open, those shortcuts are consumed rather than
invoking either file workflow. Named Save new and Recall never move that legacy
file's clean baseline; the legacy dirty flag can therefore remain set after a
named save. Returning exactly to its old saved controls may legitimately clear
that flag. Conversely, generic Load restores the whole file, including
expression, even when `--state` names a `.b3registration` file. Library scope is
applied only by the named Recall action.

The source [library contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/REGISTRATION_LIBRARY_CONTRACT.md),
[browser contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/REGISTRATION_BROWSER_UI_CONTRACT.md)
and [Save-availability contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/development/2026-12-01-prealpha/LIBRARY_AVAILABILITY_CONTRACT.md)
define the complete bounds. File work is synchronous on the main thread and may
delay the next event poll; it neither discards queued releases nor promises a
filesystem or physical input-latency deadline.

## MIDI settings, controllers and recovery

Choose **MIDI** or **Ctrl+M**. Opening the dialog requests background discovery
of exact native input names after **No input**. The query does not block the UI
event loop, painting or audio. Close and reopen to request an explicit refresh.
While **Searching MIDI inputs** is visible, No input/Apply, Disconnect and Close
remain usable; selecting a physical port requires the current query to finish.
A late result does not automatically select/open a port or overwrite a newer
Apply/Disconnect outcome. The eleven focus positions
are previous port, next port, upper channel, lower channel, pedal channel,
expression minimum, expression maximum, expression direction, Apply/Connect,
Disconnect and Close. Pointer activation and Tab/Shift+Tab use the
same controls. Arrows change selected values, Home/End select endpoints, and
Enter/Space activates; Escape closes without applying staged changes. Channels
wrap from 16 to 1. Duplicate channel choices or ambiguous exact names reject
without replacing the active route. Audio must be running before a port can be
applied. The dialog stays open so the connection result can be inspected.
The installed [expression guide](MIDI_EXPRESSION_GUIDE.md#edit-the-midi-dialog)
explains endpoint/direction edits and selected, configured, active and pending
settings. Apply alone does not change musical expression; the next admitted
CC11 uses the active mapping.

Mapped upper/lower notes are MIDI 36–96; pedals are 36–60. CC16–24 address the
respective manual's **B** drawbars in footage order, irrespective of EDIT or
SOUNDING selection. Pedal CC16/17 address the two nominal mixtures. CC11 from
any mapped division edits the same shared expression control. These changes
join the UI's desired controls and dirty/Save state; they do not select B or
re-enable a Cancelled route. CC120 value **0** removes the addressed division's
MIDI owners through scoped All Sound Off. CC121 value **0** resets shared
expression to normalized **1.0**, bypassing calibration/inversion and preserving
notes and other settings. Nonzero CC120/121 values are rejected. CC123 releases
that division's MIDI owners; values 0–127 are accepted by this receiver.
These scoped releases preserve independent UI owners. Unsupported controls
include sustain, bank/program changes, pitch bend, pressure and SysEx; there is
no hidden registration or tuning map. The
[current channel-mode guide](MIDI_EXPRESSION_GUIDE.md#channel-mode-messages-and-ownership)
describes the declared subset and its nominal-model limits.
The [MIDI contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/MIDI_INPUT.md) defines the complete admission rules.

Disconnect, observed device loss, backend/inbox fault, Panic, Session recovery
and audio Restart retire the MIDI epoch and discard old queued packets. Normal
MIDI retirement releases upper/lower/pedal MIDI owners while preserving UI
channel-zero holds; global Panic/Session recovery have their wider existing
scope. Reconnect explicitly with Apply after audio is running and retirement
has resolved. No automatic reconnect or held-note replay occurs. If shutdown
cannot establish callback quiescence, the app requires process restart.
Genuine focus loss releases UI notes and leaves the MIDI epoch active. Opening
Help, Audio or MIDI, and ordinary Escape outside the Registration library, also
release UI notes. The library's entry/exit exception is described above.
Loading controls does not reconnect or release MIDI. The
[backend contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/MIDI_BACKEND.md) records best-effort hotplug
detection and native qualification limits.

## Audio settings and recovery

Audio shows Default output followed by exact names returned by SDL, plus the
three supported rates and five supported buffer sizes. If an output is open,
the dialog starts with its obtained rate and buffer. The footer reports the
actual driver and obtained callback format. Neither number is a measurement
of physical latency.

The six modal focus positions are previous device, next device, rate, buffer,
Apply and Close. Tab/Shift+Tab traverses them; arrows cycle a focused value;
Home/End choose its endpoints; Enter/Space activates it; Escape closes. Help
has one visibly focused Close button, also operated by Enter, Space or Escape.
Painting and clicks share `audio_overlay_layout`. Opening Help, Audio or MIDI releases
UI notes and retains physical-key suppression until the corresponding key-up.

Apply closes and joins the old callback, observes the resulting coherent
controls, then opens and prepares the requested output. The explicit copied
restore precedes device start. Acknowledged musical controls survive; notes
are cleared and fresh DSP preparation resets source phase and other transient
history. MIDI is retired before this restart and requires explicit Apply to
reconnect. Failed open retains the requested choices and initial/loaded intent
for an explicit retry. No dummy-driver retry occurs. An output-removal event,
invalid callback output, or two seconds without callback progress stops the
device and leaves a readable No Audio state.

While audio is unavailable, app requests and focus remain operable. Musical
commands receive a local `NotRunning` submission result; they do not accumulate
in a stopped Session. During normal or paused-start dispatch, every command is
posted then immediately delivered to `UiModel::submitted` in array order. A
failed submission stops the original batch and processes at most one returned
recovery batch. It never retries a queue or replays discarded notes.

## Musical files and thread ownership

Without `--state`, `SDL_GetPrefPath("B3Workshop", "HammondStandalone")` supplies
the directory for `controls.b3controls`. A missing file starts the proposed
registration. A malformed or unreadable existing file displays an error and
preserves that proposal and the file. Save is explicit; exit never saves.

Load validates the whole existing B3CONTROLS1/2/3/4 file through `StateFiles` on
the main thread, then submits a copied snapshot. Loading while offline retains
the validated controls for the next explicit device start. Save uses only an
acknowledged coherent `SessionSnapshot.controls`. If edits are pending, it
waits at most two seconds; changed controls, rejection or recovery cancel the
request. The exact successfully written copy becomes the clean-file reference.
Held keys, owners, MIDI port/channel selections, audio/window settings and DSP
histories, workspace, Flat presentation and focus are never saved. All 45 previous
parameter records retain their meanings;
two appended preset selectors bring the current count to 47. The writer emits
`B3CONTROLS4`, while readers 1/2/3 remain available. See the
[fixed-registration native workflow contract](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/PRESET_NATIVE_WORKFLOWS.md) for raw
fixed memory, effective selection and independent migration checks.

The main thread owns SDL initialization, window/events, UI, painting, parsing
and file I/O. Only `AudioDevice` and `Session` enter the audio callback. Device
close joins callbacks before Session destruction; glyph textures die before
the renderer, then the window, and finally `SDL_Quit`. No file or SDL graphics
operation is added to the callback by the application.

## Reproducible smoke and diagnostics

```sh
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy \
  build-native/apps/standalone/hammond_standalone \
  --state /tmp/b3-unused-controls.b3controls --smoke-ms 600 \
  --screenshot /tmp/b3-reference.bmp --diagnostics /tmp/b3-reference.json
```

Choose a nonexistent state path when checking the proposed registration. The
test sends SDL scancode A down and up through the real event loop, observes
the corresponding held state in callback snapshots, renders actual frames,
and joins the actual SDL output. It captures a requested image while the note
is held in the copied state used to paint that frame. A queued key-up does not
change the already painted frame. Every successful smoke with a requested
screenshot must contain that held-key image; if no held frame is observed, the
application captures the final available frame and reports a failed smoke.
`runtime.screenshot_while_held` describes the captured keyboard indication,
not the callback's concurrently changing state at the instant the file is written.
The time bound describes the event-loop interval;
window/device setup, shutdown and file writing are additional work.

### Named-library reproduction without hardware

This short example opens the browser, saves `Sunday warm` as a Registration,
then explicitly recalls it. Use a **fresh writable session directory** so the
name does not already exist, and keep `unused.b3controls` absent. Save this as
`library.b3ui` in that directory:

```text
B3UIREPLAY1
duration_ms 1600
300 key_down R ctrl 0
310 key_up R ctrl
380 key_down Tab none 0
390 key_up Tab none
450 text_hex 53756e646179207761726d
580 key_down Tab none 0
590 key_up Tab none
700 key_down Tab none 0
710 key_up Tab none
800 key_down Return none 0
810 key_up Return none
1100 key_down Tab none 0
1110 key_up Tab none
1200 key_down Return none 0
1210 key_up Return none
```

Use an already built executable, or the relocated executable from the
[installation guide](STANDALONE_INSTALL.md#use-a-named-library-after-moving-the-prefix).
Substitute absolute paths before running:

```sh
hammond_app="/absolute/path/moved organ/bin/hammond_standalone"
hammond_session="/absolute/path/fresh library check"
SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=dummy \
  "$hammond_app" --state "$hammond_session/unused.b3controls" \
  --library "$hammond_session/registrations" \
  --input-script "$hammond_session/library.b3ui" \
  --diagnostics "$hammond_session/library.json"
```

These are reproduction instructions and expected results, not a new executed
qualification record. Check exit **0**, `replay.passed=true`, and the named
result: `library.before_shutdown.operation.outcome="applied"`,
`current.origin="recall"` and `save_completions=1` in that same pre-shutdown
record. The new `registrations/Sunday warm.b3registration` should contain a
`B3CONTROLS4` document; `unused.b3controls` should remain absent. Exit/replay
completion alone does not prove the named operation succeeded: inspect its
outcome and reason if the file/name, audio proof or directory is unavailable.

Reopening with the same `--library` discovers the saved entry only when the
browser opens; that preview still requires a new explicit Recall. To repeat
the create-only example, use a fresh directory or deliberately choose another
valid name. The existing
[input-replay guide](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/STANDALONE_INPUT_REPLAY.md)
defines the text/event grammar; the installed
[expression reproduction](MIDI_EXPRESSION_GUIDE.md#bounded-reproduction-without-physical-midi)
provides PowerShell dummy-driver setup and synthetic CC11 examples. Neither
example opens a physical MIDI input or establishes audible hardware output.

### Read diagnostics

JSON schema version 3 records `profile`, `runtime`, `audio`, `midi`, `presentation`,
`library`, `session`, `controls`, `smoke`, `state_path`, `status`, and `errors`.
Runtime includes the
actual video driver, renderer, window/drawable sizes and rendered image count.
Audio includes requested and obtained configurations, native float32 format,
callback/frame counts and all format/render/nonfinite/overrange counters.
Session includes the final coherent revision, sequence/recovery/fault counters,
frame clock, maximum observed peak and held state after shutdown. Controls
include all four banks, remembered `selected_banks`, raw `fixed_registrations`,
separately derived `preset_selections`, routes, expression, percussion and pedals.
The new raw values 0–9 retain fixed memory during Cancel; effective values 0–11
report Cancel/fixed/bank routing. Archived schema-2 reports remain unchanged.
Replay records also retain the pre-shutdown snapshot/running, pending-control
and pending-save predicates and desired controls used by the acknowledgment
barrier. These copied values make a failed replay diagnosable before shutdown
cleanup changes state; they do not weaken the completion requirement.
The final device counters are copied after callbacks have joined.

`library` retains the model identity, full resolved `root`, `root_resolved` and
`root_reason`, final and `before_shutdown` copies, and up to 512 changed
observations with `observations_truncated`. Each copy separates catalog
generation/completeness/staleness, selected key/preview, name draft/save scope,
`current` reference, `operation` target/outcome/reason, pending controls and the
`control_basis` phase with its desired revision/submitted sequence. It also
records model and browser Save availability, Recall availability, unresolved
startup/stopped-Load/restart intent, desired/actual controls, `legacy_dirty`,
submission/lifecycle counters and save effects/authorizations/completions.
`last_storage_microseconds` and `maximum_storage_microseconds` describe observed
synchronous storage work, not a guaranteed deadline. The retained pre-shutdown
record precedes joined cleanup; final freshness/lifecycle values can differ.
These diagnostic histories are bounded observations, not every event or proof
that an operation succeeded merely because the process exited successfully.
Earlier schema-3 reports without this additive object retain their original
source-specific meaning.

`presentation` keeps initial choices, a bounded observation history,
`last_painted`, `screenshot` and `before_shutdown` records. Each painted record
identifies workspace (`play|rotary|service`), presentation (`dimensional|flat`),
overlay, logical size and copied inspection status/frame/revision. Screenshot
identity is frozen from the actual painted frame; final shutdown data does not
replace it. These fields do not change sound-control or saved-state meanings.

`midi` identifies the compiled backend, requested and observed port, selected
channels, connection/retirement state, decoder/inbox/device counters and the
source (`none`, `native` or `synthetic-replay`). Backend availability means
compiled capability, not successful physical enumeration. Synthetic input keeps
native generation and native callback counts at zero. Optional `replay` and
`midi_replay` objects retain their respective completion results; neither is
present merely because MIDI support was compiled.

The MIDI `discovery` fields distinguish requests, starts, completions, discarded
results, failures and pending/join state at shutdown. Shutdown joins outstanding
native discovery after audio closes; the operating-system query has no promised
hard deadline. The separate `--list-midi` command still performs explicit native
enumeration rather than using the modal's background workflow.

Smoke exits nonzero for an output that is not open/running before shutdown,
missing callbacks or rendered frames, missing observed
note press/release, session faults, callback render/format/nonfinite/overrange
failures, a requested screenshot failure, or a diagnostics write failure.
Ordinary user registrations can be silent; the held-state check does not force
a gain change. Final queued shutdown release commands may be counted as
discarded by the stopped lifecycle even on a successful run.

The native acceptance tests compare the pictured middle-C key with neighboring
unheld white keys, in addition to checking copied diagnostics. Resize workflows
use an acknowledged held endpoint followed by a separate released endpoint;
each sampled observation must match a legal accepted-command prefix. A released
observation after a focused control edit is valid once the scripted key-up is
acknowledged. The [timing repair report](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/reviews/STANDALONE_TIMING_REPAIR.md)
retains the earlier failed gate and the repair's exact verification scope.

The [assignment evidence](https://github.com/tomasedisonn80/Hammond-B3-Organ/blob/main/docs/development/2026-11-13-next-phases/18-native-app.md)
records actual software/dummy execution. Dummy callbacks and rendered BMPs
establish neither a visible OS desktop nor audible hardware output, physical
latency, underruns, assistive-technology support, distribution readiness or
acoustic fidelity.

### Path identity and file admission

State, script inputs, screenshot and diagnostics must name distinct files. Existing parent
aliases are resolved even when a filename is new; existing hardlinks are also
checked. Symbolic-link leaves are rejected for these selected paths, whether
they currently resolve or dangle. Screenshot/diagnostic outputs must be regular
files or new paths. These checks precede audio activation and output writes.
They preserve the selected musical file under these admitted path cases; they
do not claim protection against concurrent hostile filesystem changes.

Named Save new additionally checks its root, destination and owned staging paths
against the selected state, both scripts, screenshot and diagnostics before
their respective writes. A protected-path collision is refused. Use separate
session paths and an ordinary library directory; candidate symlink/nonregular
leaves are rejected. Create-only publication preserves an existing destination
and exposes a complete new file, but does not promise a power-loss durability
guarantee or isolation from arbitrary concurrent filesystem changes.
