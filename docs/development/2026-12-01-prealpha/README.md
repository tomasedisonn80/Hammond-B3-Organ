# Nominal dry-organ developer pre-alpha

This 1 December 2026 increment adds a usable named Registration/Performance
browser to the standalone application and CC11 expression mapping to the VST3
controller. It builds on `fa48edad313f8f888b5a256147527496589ae179` and preserves
the existing nominal dry Engine, 47 parameter identities, plugin UUIDs and
`B3CONTROLS4` state with readers for versions 1–3.

The [scope](SCOPE.md), [readiness matrix](READINESS.md),
[local qualification](reports/local-qualification.json) and
[checkpoint](CHECKPOINT.md) distinguish completed implementation from remaining
platform and product gates. This document records the reviewed local candidate;
the exact published commit and its hosted outcomes must be assessed separately.

The first candidate is retained in
[draft PR #1](https://github.com/tomasedisonn80/Hammond-B3-Organ/pull/1).
Its [original hosted record](reports/first-candidate-ci.json) and separately
reviewed [Windows portability corrections](WINDOWS_PORTABILITY.md) preserve
failed, successful and cancelled observations. The successor changes one explicit
SDL conversion and one test's path expectation, with separate local qualification.
Use the PR's actual revision for later hosted results; main/session closure still
requires the missing A087 worker route and the remaining acceptance gates.

## Start with the standalone

For keyboard and pointer use, start with physical MIDI disabled. The following
POSIX-shell example assumes a normal desktop with the prerequisites in the
[SDL dependency guide](../../STANDALONE_DEPENDENCY.md), a C++20 compiler,
CMake 3.21+ and Python 3.10+. Run it from a fresh repository checkout. Choose a
new SDL destination outside the source tree; the acquisition helper will not
replace an existing checkout.

```sh
python3 tools/acquire_sdl2.py --destination ../SDL2
cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DHAMMOND_BUILD_STANDALONE=ON -DHAMMOND_BUILD_VST3=OFF -DHAMMOND_ENABLE_MIDI=OFF \
  -DHAMMOND_SDL2_ROOT="$PWD/../SDL2"
cmake --build build-native --config Release --target hammond_standalone --parallel 3
mkdir -p ../hammond-dev-session
build-native/apps/standalone/hammond_standalone \
  --state ../hammond-dev-session/session.b3controls \
  --library ../hammond-dev-session/registrations
```

For a multi-configuration generator, the executable is beneath
`apps/standalone/Release/`; Windows also adds `.exe`. Read the
[complete app guide](../../STANDALONE_APP.md) for audio selection, playing,
resize, Flat presentation and physical MIDI setup. The current managed
qualification used dummy SDL audio/video and software rendering; those settings
are evidence conditions and are separate from a normal desktop launch.

A fresh named library starts empty. Its parent directory must exist; opening or
Refresh does not create the library. The application supplies its proposed
audition registration when no legacy state exists, so keyboard playing is
available before saving your first named entry.

Open the browser with **Ctrl+R / Command+R** from any instrument workspace or
Help. Selecting a row changes its preview. Choose **Recall** explicitly to
apply it. Registration Recall preserves the latest desired current expression;
Performance Recall also restores expression from the file. Use a valid ASCII
name of at most 48 bytes and **Save new** to create a new entry. Existing files
are never overwritten by that action. Refresh rereads the catalog. Legacy
Save/Load remains a separate complete-state workflow.

Save availability follows an actual acknowledged control basis. Startup defaults,
a queued restore and a cleared Pending flag do not imply proof. Read the shown
reason if an action is unavailable or unconfirmed. Original held-key and pointer
releases remain owned by the instrument across browser entry and closure.

## Use the plugin

Follow [VST3 build](../../VST3_BUILD.md) to acquire the pinned SDK separately,
configure `HAMMOND_BUILD_VST3=ON`, and build/test `HammondB3`. The SDK requires
CMake 3.25+. [Local installation](../../VST3_LOCAL_INSTALL.md) stages and relocates
the bundle; it does not register it with a DAW automatically.

Build `hammond_vst3_test_inputs` or `check_vst3` before native validation; building
only `HammondB3` does not supply the validator prerequisite. For standalone
acceptance, build `hammond_standalone_test_inputs` before invoking its CTests.
Both explicit install components are copy-only: installation builds nothing and
rejects an existing payload.

The plugin uses the host's generic controls. It has no custom plugin editor or
embedded standalone browser. Its default drawbars are muted; select a sounding
registration in the host before expecting audio. Once initialized, its controller advertises CC11
on all three event buses and all sixteen channels as the existing shared
expression parameter. Other controller numbers are not newly mapped. The
[controller contract](../../VST3_CONTROLLER.md) and
[actual-host protocol](HOST_ACCEPTANCE.md) define routing, automation, state, lifecycle and session checks. The protocol's DAW cases remain `not_run` until
observed in a named host with an identified module.

Version metadata remains `0.1.0` in the coordinated CMake/plugin/ABI expectations.
Use commit, tree and module hashes to identify this increment. No release-version
bump, tagged binary release or signing operation is implied.

## What the local evidence establishes

| Area | Observed result and boundary |
| --- | --- |
| Original coherent Release run | 269/272 in 910.38 seconds. Two P1 source-admission refusals and a legacy MIDI navigation regression remain in the original log/XML. |
| P1 repair | 95 source methods; 191 checks including 62 numerical criteria; 2/2 CTests. Exact source reversals preserve prior branches, criteria and failures. |
| Legacy modal repair | Eight current-app suites in the first 9/9 batch, followed by a separate 3/3 rebuilt-consumer batch. Its first old-probe observation is excluded from final-main qualification. |
| SDK-free build | All-target Release build and 7/7 new pure suites; 216 registered tests are inventory, not a full 216-test execution. |
| VST3 | 8/8 local gates and 47 actual-module validator successes, with unsupported-rate and teardown diagnostics retained. No DAW qualification follows from this. |
| Sanitizers | First-candidate/pre-portability browser-input and maximum MIDI-navigation wrappers pass 2/2 with address/undefined checks. Local leaks are disabled because the original tracing environment rejects LSan; hosted strict policy remains unchanged. |
| Visuals | Nine actual application captures and an independent admission. Two complete closed-instrument frames remain pixel- and PNG-identical to their genuine retained baseline. |
| Installation | Two literal installed-guide workflows ran from a relocated 17-file MIDI-OFF package. The final documentation-only copy refresh preserves the executable, scripts and the other 16 payload files. |

These are separate source-bound observations, not a new 272/272 full run.
The [final gallery](gallery-final/manifest.json),
[failure census](reports/failure-retention.json) and
[integration record](ROOT_INTEGRATION.md) retain provenance and concrete
missing-evidence limits. All 707 final source-envelope inputs are recorded;
the unchanged Engine/compatibility boundary is independently admitted.

## Continue development

The user requested 100 actual distinct new workers, scheduled with at most three
workers alongside root. [Assignments](assignments.json) retain actual identities,
owned tasks, accepted notes and hashes. Follow-ups and historical sessions add
no credit. The [checker](check_session.py) checks records only; it does not prove
dispatch, product quality, publication or hostile concurrent filesystem safety.

Root owns final acceptance and guarded, nonforced main publication. Bind hosted
results to the exact published commit and inspect all required core, native and
VST3 jobs, including strict leak checks, source rehash and relocated packages.
Preserve original failures and wait for terminal jobs before any further
same-ref publication; an unchanged retry is not a repair.

Next product work requires named DAW/device/display journeys, native accessibility,
separately reviewed header name/arrows, callback retirement/deadlines, identified
physical measurements and connected scanner/AO-28/Leslie models. Rights and
signed distribution also remain open. The complete [M0–M9 plan](../../PLAN.md)
and literal whole-interface 1:1 obligation remain unwaived.
