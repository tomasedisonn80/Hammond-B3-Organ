# Developer pre-alpha readiness

Assessment: **1 December 2026, A082 local review with root candidate/portability updates**. The nominal dry developer scope has
source-bound local implementation, regression, capture and installation evidence.
**Final main integration, session closure and the complete required hosted matrix
remain pending.** The first draft candidate and its original CI outcomes are
recorded in the [source-specific matrix](reports/first-candidate-ci.json);
the [Windows successor](WINDOWS_PORTABILITY.md) has separate local evidence.
All100 substantive handoffs are now accepted, but the
unchanged strict record check fails on A087's unavailable canonical routing name.
The [candidate preservation decision](reports/candidate-preservation-decision.json)
keeps main integration and final closure blocked while permitting a separate draft PR. The [checkpoint](CHECKPOINT.md),
[root integration record](ROOT_INTEGRATION.md) and
[local qualification receipt](reports/local-qualification.json) own subsequent
outcomes; this matrix does not turn an outstanding gate into a pass.

The [frozen scope](SCOPE.md) is a usable developer increment, with the standalone
Registration/Performance browser and VST3 CC11 mapping. The Engine remains nominal
and dry. The [complete M0–M9 exits](../../PLAN.md#milestones-and-exit-evidence)
remain binding. Neither worker completion nor this assessment establishes product
release, measured fidelity or literal whole-interface 1:1. The older
[release assessments](../../RELEASE_READINESS.md) retain their dated sources and
inventories.

## Source and execution boundary

The reviewed overlay is based on `fa48edad313f8f888b5a256147527496589ae179`.
Local configuration is Release, GNU 14.2.0, CMake 3.31.6, pinned SDL 2.32.10 and
VST3 SDK 3.8.1; physical MIDI is OFF. Native application observations use SDL
dummy audio/video and software rendering. Full identities are in the
[707-input envelope](reports/local-qualification.json),
[gallery provenance](gallery-final/manifest.json) and linked admissions.

| Current input or consumer | SHA-256 prefix | Coherence evidence |
| --- | --- | --- |
| `apps/standalone/main.cpp` | `f886b186` | [A081](notes/A081.md) admits the exact legacy-modal repair and both main consumers. |
| Standalone executable | `7436d961` | Actual current-app tests, final gallery and relocated guide executions bind this executable. |
| Calibration probe | `a35e7702` | Textually includes main; separately rebuilt and executed after the old-probe observation. |
| `UiModel.h` / `UiModel.cpp` | `66992a72` / `106ca22e` | [A080](notes/A080.md) verifies compiled fixture dependencies, linked support/drawing archives and the actual UiModel archive member. Current headers and compiled model are coherent. |
| Browser painter | `e12bc588` | The retained 65-paint qualification and final gallery bind unchanged painter bytes. |

All **703 original inputs** were unchanged across the full run. The first
candidate's later **707-input** before/after maps are equal and match that reviewed
overlay. At that stage, exactly three of the original 703 inputs changed: main,
the P1 comparator and its Python test.
Four P1 runtime inputs were added: the complete browser patch, existing recall
patch and two historical UiModel source files. This records source continuity;
it does not claim a new full-suite execution. [A078](notes/A078.md),
[A080](notes/A080.md), [A081](notes/A081.md).

The Windows portability successor changes two inputs relative to that candidate:
an explicit focus-event conversion in ScriptedInput and a native-path expectation
in the same P1 Python test. The other705 inputs remain unchanged in its separate
[707-input map](reports/windows-portability-inputs.json). Its rebuilt GNU Release
application, calibration probe, replay fixture, object and archive are byte-identical
to their retained originals. Seven native gates and95 source methods pass locally;
the [independent reviews and raw results](reports/windows-portability-local.json)
keep these observations separate from both original Windows failures and later CI.

## Frozen-scope acceptance matrix

| Scope acceptance | Actual available evidence | Remaining final gate |
| --- | --- | --- |
| Coherent Release core, standalone and actual VST3 build; affected regressions, validator and new features | All-target native Release build completed. The original full run is **269/272**, with the separately admitted P1 and main repairs below. [A078](notes/A078.md) admits an SDK-free all-target build and **7/7** new pure suites; 216 registrations are inventory, not 216 executions. [A079](notes/A079.md) admits **8/8 actual VST3 gates**, including the actual-module validator's **47 successes / zero failures**. | The first candidate's pre-portability address/undefined diagnostic passes 2/2; root must finish final documentary/source integrity and source-specific hosted gates. Preserve configuration differences, validator diagnostics and every original failure. No new local full272/272 or SDK-free full216/216 execution is claimed; named hosted results are separate. |
| Registration/Performance selection, preview, explicit Recall, Save new, Refresh and durable files; Registration preserves latest desired expression | Current-app `library_app`, `library_midi_app`, `library_cli` and `library_stopped_app` pass in the [local receipt](reports/local-qualification.json). The [10-method / 14-process journey design](notes/A019.md) covers preview-only selection, both recall scopes, canonical saves, collisions and separate-process reopening. [Recovery-before-Recall](notes/A029.md) and ordinary dispatch regressions preserve valid pending CC11 while rejecting discarded stale intent. [Installed guides](notes/A076.md) produce one exact 455-byte canonical Save followed by explicit Recall. | Bind the accepted overlay and these receipts to publication, then observe the same feature suites on the required platform configurations. Installed distinct-control/both-scope recall, pending expression, reopening and collisions remain additional package journeys; the installed guide alone exercises unchanged-control Recall. |
| Model-owned Save availability, genuine post-Start proof and fresh final storage authorization | [Availability coverage](notes/A013.md) has 24 behavioral groups for phases, exact revision/sequence, staged Load, freshness, exhaustion and final authorization. Current native startup, stopped/restart and Save journeys pass; the final installed run shows one effect, authorization and completion after genuine startup proof. The [model guide](../../LIBRARY_MODEL_GUIDE.md) and [native hook contract](../../design/LIBRARY_NATIVE_INTEGRATION_NEXT.md) retain the ordering. | Preserve the distinction between a valid model projection, actual acknowledgment and the fresh storage callback. Final hosted execution must use coherent consumers and unchanged guards. Default snapshots, a queued pre-Start restore or `controls_pending == false` alone remain insufficient proof. |
| Original held-input releases survive browser entry/exit; modal repeats cannot activate notes or parameters | Current pure `browser_holds`/`browser_input` and actual `browser_input_app` pass. The duplicate-Down correction and retained original negative control are recorded in [root integration](ROOT_INTEGRATION.md). [A081](notes/A081.md) verifies unchanged browser physical ownership, real-Up handling, modifier/repeat rejection and the restored legacy 256-event navigation path. | The first candidate's pre-portability instrumented browser-input and maximum MIDI-navigation wrappers pass 2/2; complete exact-source hosted runs. Real OS keyboard/pointer/capture/focus and hardware MIDI journeys remain separate from replayed SDL events. |
| Actual software captures at minimum/canonical/Flat sizes; preserved closed instrument | [Final gallery](gallery-final/manifest.json): **9/9** actual captures at app `7436d961`; [A075](notes/A075.md) admits all views with 1,756 checks over 328 identity paths. Canonical Dimensional and minimum Flat closed pairs each have zero changed pixels and identical PNG bytes. The complete 65-paint fixture retains capacity, clipping, text and feedback coverage. | Keep source, executable, state and pixel identities with publication. Header name/arrows remain explicitly deferred. The software gallery supplies no real-display/DPI, native accessibility or whole-interface 1:1 acceptance. |
| Source-specific evidence, honest limits, clean install/package check, guarded main publication, independent identity and terminal CI | [Final installed-guide receipt](reports/installed-guide-final.json) and [A076](notes/A076.md) admit **17 unchanged MIDI-OFF files**, a moved prefix, unrelated working directory, canonical Save/Recall and calibrated synthetic CC11 at expression 0.75. A later [copy-only metadata refresh](reports/installed-metadata-final.json) verifies the final guide and the other 16 byte-identical payload files; both original stale-hash preflight refusals remain retained. [A079](notes/A079.md) admits the actual four-file VST3 bundle and relocated ABI check. [A077](notes/A077.md) admits the strict CI inventory of 55 tests / 46 binaries / 87 sources and fail-closed hash probes. | The first draft candidate has independent API/Git commit/tree/parent/content verification and its own [CI matrix](reports/first-candidate-ci.json). Changed successor qualification remains source-specific. All100 handoffs are accepted; A087's missing canonical route still blocks the unchanged strict checker. Final main integration and session closure remain blocked. Root records later outcomes in the [checkpoint](CHECKPOINT.md) and draft PR; configuration inspection cannot replace execution. |

## Preserve the qualification sequence

| Observation | Exact interpretation |
| --- | --- |
| Original full Release run | **269/272 in 910.38 seconds**, zero skipped/disabled. Retain the [original log](reports/full-native-original.log) and [XML](reports/full-native-original.xml). Two P1 gates refuse newly extended UiModel source before numerical screens; MIDI CLI retains three navigation entries versus 256. The original failed child's complete diagnostics were not retained. |
| Separate P1 repair | [A080](notes/A080.md) admits **95 source methods** and **62 frozen numerical screens / 191 checks**, with **2/2 CTests**. The [report](reports/p1-browser-final.json) is candidate-only, one canonical frame, not a newly executed paired comparison. The earlier 192-check forecast was wrong: successful stability guards do not increment the check counter. Both patch stability checks still execute; no numerical criterion was removed. |
| Separate main repair | [A081](notes/A081.md) admits eight current-app members of the first 9/9 batch; that batch's calibration result used an older probe. A separate **3/3** batch uses the rebuilt calibration probe plus native MIDI and workspace replay: eleven distinct first-candidate affected gates in total. Unchanged MIDI CLI passes 23 methods / 159 children, including all 256 immediate transitions. |
| Sanitizers | The earlier **9/9 ASan/UBSan diagnostic** binds pre-modal-repair main `97423a96`. The final main `f886b186` passes **2/2 in 54.44 seconds**: browser input (8 methods / 9 children) and MIDI CLI (23 methods / 159 children), admitted by [A084](notes/A084.md). Both observations use `detect_leaks=0`; the rebuilt calibration probe is not executed by the final two wrappers. Deliberately failed MIDI cases do not all exclude additional stderr. The [original strict local LSan failure](local-sanitizer-environment.json) remains retained; hosted leak policy is unchanged. |

The P1 admission gap and legacy modal dispatch regression were fixable defects
with preserved failures and separate repairs. The deferred feature, acquisition
and platform boundaries below are incomplete scope or missing evidence; they
must not be disguised as repaired code failures or closed by the number of
workers.

## Concrete follow-on inputs and tests

| Open boundary | Next inputs and acceptance |
| --- | --- |
| Real hosts and devices | Select named DAW/version/OS combinations, exact module hashes, audio interfaces, MIDI controllers and driver settings. Execute scan/discovery, three-bus CC11 mapping across admitted channels, all 47 descriptor identities, automation, current/legacy state save/reopen, multiple instances, deactivate/restart/rate changes, controller disconnect/reconnect and held-owner release. Retain projects, logs, underruns, measured latency and callback timing under specified workloads. [Current actual-host protocol](HOST_ACCEPTANCE.md), [A079](notes/A079.md). The older host-integration document retains historical parameter/state inventories. |
| Strict LSan and platforms | Run the exact published inputs in the required Linux, Windows and macOS configurations, including MIDI ON/OFF, strict ASan/UBSan/leaks, source rehash, package relocation and payload inspection. Preserve the historical Intel preset-raster **30.07 s / 30 s** timeout and Apple cancellations; investigate with unchanged workload/guard and retain nonexecution explicitly. The local tracing failure supplies no leak result. [CI admission](notes/A077.md), [plan](../../PLAN.md). |
| Deferred header, native accessibility and display | Freeze a separate header name/arrows contract against accepted H1/P1/T3 composition; independently compare actual app frames and protected controls. Implement and inspect the native accessibility provider, then run keyboard/focus, names/roles/values/actions, screen-reader, Flat/reduced-motion, real DPI/resize and pointer alignment journeys on identified systems. Ctrl/Command+R from instrument or Help remains this increment's entry. [Native design](../../design/LIBRARY_NATIVE_INTEGRATION_NEXT.md), [accessibility proposal](../../design/NATIVE_ACCESSIBILITY_JOURNEY_NEXT.md). |
| Physical fidelity and connected models | Identify the B-3/generator/AO-28 and cabinet revisions, permissions, calibration, clock and loaded signal boundaries. Acquire immutable source/contact/dry/cabinet captures with uncertainty and held-out groups. Resolve scanner G5 and the separately owned ScannerLineFoh gates; admit connected revision-specific AO-28 and separate Leslie 122/147 electrical models, then dry-organ validation before cabinet fitting. R4 ownership, R5 audible policy and R6 Engine integration remain separate. [Full plan](../../PLAN.md), [acquisition sequence](../../CALIBRATION_NEXT_ACQUISITION.md). |
| Callback retirement and deadlines | Inject failure below the pinned RtMidi WinMM/CoreMIDI close paths; record native close results, retained storage and actual OS callback retirement before reclamation. Test disconnect/restart and late callbacks on the selected platforms, then measure deadline/underrun behavior on real audio devices. The documented A47-N1 observability gap is source-proven risk, not an observed use-after-free; synchronous fixtures and sanitizers cannot prove OS retirement. [Recovery review](../../reviews/PRODUCT_NATIVE_RECOVERY_REVIEW.md). |
| Licensing, runtimes and signed distribution | Record the owner's project license, atlas/embedded-art and recording/asset permissions, Windows SDK-logo treatment, and actual dependency/runtime payloads for chosen OS/architecture targets. Verify notice completeness, clean-target installation/update/uninstall, signing/notarization and the resulting payload identities. The 17-file same-machine relocation retains source/build availability and does not establish these exits. [Rights inventory](../../DEPENDENCIES_AND_RIGHTS.md), [source rights](../../research/RIGHTS_AND_SOURCES.md), [A076 limits](notes/A076.md). |

No row waives the 47 parameter identities, plugin UUIDs, `B3CONTROLS4` with readers
1–3, 91 shared free-running sources, four banks, 147 playing keys, 24 presets,
68 controls, nominal dry synthesis or legacy file semantics. Root owns final
acceptance and the forward record of every remaining gate.
