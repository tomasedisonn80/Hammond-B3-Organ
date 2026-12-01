# Root integration work

Root work does not count toward the 100 distinct worker assignments.

## Implemented adapters

Added bounded `text_hex` replay records and the six browser keys to
`ScriptedInput`. Existing event identities, file/event/time bounds and markers
remain unchanged. Text owns a zero-terminated fixed SDL-sized array; invalid
decoded input rejects the complete plan. A014 independently extends parser,
transaction, copied-plan and actual SDL queue tests.

Added `RegistrationBrowserModel.cpp` to the SDK-free support library and
`RegistrationBrowserView.cpp` as a separate object in the native drawing
library. Both the real application and calibration probe link the same painter.
Existing InstrumentView fixtures do not invoke the new overlay.

## Regression-driven repairs

The first application/calibration/MIDI-replay run rejected the additive
`library` diagnostics member at the existing exact-schema boundary. Root
extended `test_standalone_app.py` with complete nested library state, receipt,
catalog, restoration, availability and counter schemas, preserving every old
field/type assertion. Registration joins the enumerated overlay values with its
own seven-stop focus bound. No arbitrary extra-member acceptance was added.

After that extension, calibration and MIDI replay pass. The remaining startup
assertion exposed a real status defect: a proved saved-file restore still
displayed “await acknowledgment.” Root changes the status only when the exact
desired revision and submitted sequence become Proved, after clearing the
application restore gate. Saved startup, stopped Load and retained restart have
explicit acknowledged messages; outstanding errors are preserved. The existing
startup expectation remains intact. Independent lifecycle review and rebuilt
execution are required for this source change.

## Evidence boundaries

Adjacent `evidence/` retains original configuration, build and test outcomes,
including the missing-validator setup invocation, initial missing-target
configure invocation, initial schema failures and the later stale-status
failure. They are not overwritten by repairs. Initial browser Save-new capture
is an integration probe, distinct from final coherent-source qualification.

The local strict leak check exits inside LeakSanitizer with a tracing-related
environment error. A separately labeled address/undefined diagnostic disables
only local leak scanning and passes; it does not satisfy the strict leak gate.
Hosted instrumentation, leak policy, fixture workloads and deadlines remain
unchanged. Source-specific final results belong in the session acceptance
report, not in worker completion counts.

## Independent review follow-ups

A017 found that lifetime error counts incorrectly suppressed a later successful
restore status and that default Startup recovery lacked a matching message. Root
now tracks ownership of the specific pending-restore message. Ordinary messages,
failures and expiration clear ownership; only matching proof or explicit newer
control intent may replace it. The actual bad-device → AUDIO Apply default probe
recovered audio, proved revision/sequence 2/2 and displayed “Startup controls
acknowledged. Audio is running.” Original errors remain in replay failure
accounting, so that deliberate-error run correctly exits nonzero.

A015's initial navigation test assumed Refresh was disabled during named
operations. A020 independently checked the frozen contract, design and existing
model/storage regressions: a newer presentation-only Refresh is explicitly
allowed. Root corrected only that new test oracle to require the Refresh intent
and preservation of pending operation identity/target. Production gating is
unchanged; Recall and Save retain Busy admission. Original failing output stays
in evidence. A mistaken relative-build-directory CTest invocation is also kept.

A020 found native SDL text input starts enabled implicitly during video
initialization, while the application flag began false. Root explicitly stops
it after video initialization, synchronizes subsequent transitions against
SDL_IsTextInputActive, reports that actual native state in diagnostics, and
stops any active native text input at destruction. A022 owns independent
actual-app lifetime coverage; execution acceptance remains separate.

Appended `focus_gained` to the replay grammar and enum without changing existing
event identities. It queues the actual window SDL focus-gain event; A022 uses
it to distinguish focus-loss stopping from real Name-field resumption.

A019's first real-app run had 13 failures at its new global no-sound count
assertion. Even the zero-event startup contained two genuine initial native
Hidden/FocusLost ReleaseUiNotes posts before focus gained. Root changed the
oracle to anchor the non-control count to copied pre-action observations and
require it unchanged throughout all browser actions and before cleanup. No
production event handling changed. All 10 methods / 14 real-app journeys then pass;
original logs and executable/source hashes remain retained. Independent review
of that oracle correction is scheduled before final admission.

A028 identified a real Recall ordering defect: copying desired controls before
adopting the fresh read could carry a discarded pending CC11 through recovery
and reintroduce it as the expression of a new Registration Recall. Root now
feeds that same fresh observation/time into LibraryModel, adopts it into UI,
then copies latest desired controls and requests Recall. A genuinely pending
CC11 survives UiModel reconciliation; a resolved/discarded/recovered intention
rolls back before merging. No pump or post is inserted between read and merge,
and deferred MIDI retirement remains after the one-token dispatch. A029 owns
independent public Session/UiModel/LibraryModel regression and a stale-copy
negative control; main integration and source-specific reruns remain required.

## Fractional browser fill correction and independent observation admission

A025 first failed canonical 1672x941 at scale1.5 on the extra panel pixel
(474,225); the retained failure is browser-raster-focus-first.log/xml. A033
independently traced pinned SDL software float-rectangle truncation versus
the existing pixel-center Drawing raster. Root changed only the new outer
panel fill to existing rounded(radius0), leaving global Drawing and the
instrument renderer untouched. The unchanged fixture then passed panel
coverage and failed the predicted complete-caret row in
browser-panel-raster-second.log/xml. Root changed the Name caret and selection
fills to the same radius0 path, inside the unchanged exact NameClip. Neither
failure nor the independent raster oracle was removed. Execution follows.

A032 independently admitted the local instrumented held-prefix diagnosis:
copied histories need not contain every intermediate command state. The full
2450ms/19-action journey retains every copied-prefix, sequence, editor, count,
file and acknowledged-empty assertion, while a new 1750ms/13-action prefix
process must acknowledge precisely the held owner before cleanup. This adds
workload and retains the 9s child/90s CTest guards. Release and local
address/undefined reruns use the changed fixture; the original failing source
and diagnostic evidence remain separately retained. This admission does not
change the historical preset-raster deadline or qualify leak scanning.

The unchanged A025 raster now passes47 painter calls,502081 checks,9235 literal
glyph cells and45664112 exact panel/clip pixel checks, including47 renderer-state
restorations. A029 passes5groups/8journeys with7263assertions,362real snapshots,
58renders,860posts and2stale-order negative controls. Release four-gate selection
passes33.42s; the separately labeled local address/undefined diagnostic passes
4/4 in44.39s with detect_leaks=0 solely for the retained tracing limitation.
A031 executes8methods/10processes, including both symlink cases andall5protected
paths. A032 executes7methods/8processes; its held endpoint passes instrumented.
The corrected source and original failed-source evidence remain separate.

Literal maximum-name Sans metrics in A025 establish current-line width816.375
units and operation-line width783.25 within824available at minimum size. This
corrects A021's source-only823.875 current-width calculation; it is not a claim
that A021 ran the painter.

## Native duplicate primary Down correction

A043 independently found that the instrument branch attempted SDL capture even
when UiModel ignored a duplicate primary Down held through browser Close. The
resulting refusal fabricated CaptureLost and cleared physical suppression. The
retained original actual-app diagnostic (duplicate-browser-down-first) reports
3On/3Off/3capture attempts where only2/2/1 are legitimate, despite replay.passed
true. Original binaryca6fb169 and main2819ea bytes are retained. The first
summary helper's wrong JSON key failed only after application completion; the
corrected extraction uses the original JSON without an app rerun.

Root added a read-only UiModel::pointer_press_active accessor exposing the
existing physical-down state. The adapter computes freshness before dispatch
and gates both capture acquisition and refusal handling on it. Duplicate Downs
still reach both models; original Up, genuine loss, fresh/header capture and
all existing owners retain their behavior. The unchanged diagnostic with main
1aec1850 and binary25ee737e now reports exactly2On/2Off/1capture, exit0 and
acknowledged replay, with complete evidence separately retained. A045 adds
an independent actual-app regression with the same relative twelve actions,
translated200ms to retain the existing300ms startup guard. No old method/helper
or9s/90s deadline changed.

A045's new regression fails once on the original retained binary because an
unexpected musical prefix appears at1377ms before the legitimatefresh1600ms
press. This is an earlier guard than the root helper's assumed3!=2count check;
the original helper failure is retained, and corrected admission uses that same
log without fixture changes or app retry. On repaired binary25ee737e, the two
pure held/input targets and full8method/9process native suite pass3/3 in22.99s.
Both raw duplicateDown probes, exact scripts, diagnostics and binaries remain.

## A048/A052 presentation corrections and A054–A059 recovery admission

The original full-capacity painter failed A048’s unchanged new literal-glyph oracle (`browser-capacity-original.log/xml`). Root preserved that fixture and original painter identities, then retained the model-owned nonempty Save reason for CatalogUnavailable. With only that correction, the complete 65-paint A052 extension failed the original Unconfirmed heading’s exact dedicated bounds in the first Save deadline/action/Dimensional case (`browser-unconfirmed-original.log/xml`, 1.64 s). No earlier 55 cases or guards changed.

Root made generic Unconfirmed wording neutral, Save headings say “Save cancelled”, and Save’s operation footer say “no file was committed” followed by the exact model reason. Recall retains its later-audio qualification. Save may also be Unconfirmed on a resolved-controls mismatch; neither branch invents a timeout. The unchanged 65-paint fixture passes in Release: 627,537 checks, 13,125 literal glyph cells, 57,760,112 exact pixel checks and 65 renderer restorations, 1.72 s (`browser-feedback-corrected.log/xml`). Local ASan/UBSan diagnostic is pending; strict local leaks remain blocked by the separately retained ptrace failure.

The expanded native input wrapper passed Release but the later local address/undefined run failed three startup-helper assertions while its new duplicate-Down case passed (`duplicate-pointer-address-undefined.log/xml`). All application subprocesses returned zero; the failure requires a sampled, fully acknowledged startup copy before 300 ms. Original bounded failure excerpts contain no complete replay history. A056 independently found retained Library Proved copies at 305 and 332 ms in two cases, and a Proved copy at 7 ms in the text-lifetime case; these are observation times, not callback timing. Root admitted a narrowly changed helper using the independently recorded pre-action successful submission count as origin, with exact restore identities and an actual INITIAL/EMPTY acknowledgment witness retained anywhere in history. All event schedules, prefix sets, counts, and 9/90-second guards remain. Execution of that changed helper is still pending.

A054 independently corroborated A055’s ordinary dispatch defect: fresh recovery is first adopted after a new `ui_.submitted` call, erasing its pending identity; constructing complete controls before adoption may also resurrect discarded unrelated fields. A057 is independently constructing real-Session positive and stale-order negative regressions, including the equal-value stale no-op. A059 reviews root’s proposed callable dispatch boundary. No Session/Engine changes are proposed, and a coherent observation plus later post is not claimed atomic.

### Assignment checker boundary

A058 independently ran42 finite probes and reproduced an ancestor-replacement race between static `lstat` checks and final open. Root admitted the finding and narrowed the checker’s own documentation to its actual stable, trusted-checkout/static-path contract. This repository bookkeeping utility is not a hostile-namespace containment boundary; descriptor-relative traversal would need its own portable design if that became a requirement. No validation branch or completion criterion changed. Exact original findings and A051/A058 notes remain intact, including byte-only note checks and the fact that records do not prove external dispatch.

### Implemented dispatch repair and changed-source Release qualification

Root converted every UiModel dispatch producer, including paused restore and shutdown releases, to one synchronous callable. Ordinary dispatch admits/adopts one fresh observation and flushes deferred MIDI recovery before constructing actions; that same observation supplies the control basis. Named Recall keeps its already issued token without another read or registration. A decoded controller packet checks the MIDI epoch after that flush and emits nothing if retired. No post-submit adoption of the older observation remains. Source97423a96eee8bd6e7b2f3c2ce9088d9b04219dd12af826d8178f0e334fe90fa6; original1aec1850 bytes are preserved in `main-before-a059-dispatch.cpp`. A059 independently admitted this ordering; A062 reviews actual implementation.

The coherent Release selection passed9/9 in82.31 seconds (`recovery-dispatch-release.log/xml`): four pure suites plus all five new native library/input/MIDI/CLI/stopped wrappers. A057 passed7groups,15,445assertions,333 real snapshots,43renders,2,367 actual posts,15decoded CC11 packets and6 stale-order negative controls. A029 passed its unchanged5groups/7,263assertions. Native wrappers passed10/8/3/8/3methods respectively with original guards. A056’s narrower helper passed its8methods/9journeys; original ASan startup-oracle failures remain retained. These public-model cases do not execute main’s retired-MIDI packet policy.

The65-paint fixture also passed the separately labeled local address/undefined diagnostic in9.93seconds (`browser-feedback-address-undefined.log/xml`), with strict local leak qualification still blocked. A061 found that the new BrowserView object depends on support/core symbols while the drawing target declared SDL alone; existing consumers linked support explicitly. Root admitted and added the normal drawing target’s PUBLIC support dependency, preserving the separate apron-unavailable target and acyclic SDK boundaries. Subsequent coherent rebuild/requalification will bind this build-graph change.

The rebuilt9-suite local address/undefined selection passes9/9 in88.48seconds after the drawing dependency correction (`recovery-dispatch-address-undefined.log/xml`). All five native wrappers retain their unchanged method counts and guards. This is explicitly detect_leaks=0; original strict LSan/ptrace failures and all prior startup-oracle failures stay retained. A062 independently admits all17 actual callable sites at main97423a96, including named-token and retired-MIDI exceptions. Root has begun a coherent all-target native Release build; no full-current-suite or final-source gallery claim yet.

## Actual A001–A071 / original full-run outcome

71 distinct workers dispatched; A001–A068 handed off and accepted. A069 owns only the P1 comparator and new complete browser patch, A070 owns its independent tests, and A071 investigates the original MIDI navigation-history failure. No worker count includes follow-ups or previous sessions.

The full coherent native Release run completed **269/272 in910.38s**, with no skipped or disabled CTests. Root verified all703 frozen build/test/source/data/asset inputs unchanged across the run and retained the complete original log/XML plus before/after identities. Failures are `python_test_compare_performance_plate`, `test_standalone_performance_plate_numerical` and `test_standalone_midi_cli`. The first two refuse the newly extended UiModel source before current numerical screens execute. A068 independently admits only an exact complete browser→A26→original reversal; all62 screens, original numerical criteria, historical branches and paired refusal stay intact. The additional patch stability guard is additive, not a removed criterion. A069/A070 received edit GO only after full-run completion and source-stability verification.

The MIDI failure retained only three of256 expected modal navigation history entries in one maximum-script subcase; child execution succeeded, but the assertion failed. Its cause and available original payloads require independent diagnosis; no unchanged retry or threshold/workload reduction is admitted. A071 owns that review, with all production edits still root-owned.

The nine final-source gallery captures are running under unchanged2,200ms journeys and9s guards after the full test run has ended. A065's helper preserves originals and partial failures. A066 workflow and A067 rights reviews are accepted. SDK-free refreshed qualification, original failure resolution, final gallery admission,100 completed records, publication and source-specific hosted outcomes remain open.

### Legacy MIDI dialog regression and admitted repair

The original full run's test261 is a deterministic source regression: the newly added physical-freshness gate prevented253 of254 non-repeat Tab Downs from reaching the pre-existing MIDI modal handler. The unchanged256-event zero-time oracle and UI recorder remain valid; this is not audio-snapshot timing. A071 independently admitted restoring unconditional `modal_key(input)` only in the non-Registration modal branch, with all existing repeat/modifier filters, browser physical bookkeeping, real-Up handling and fresh opening shortcuts preserved. Root independently reached the same mechanism. Original main97423a96 bytes and full failed run are retained; new main isf886b186755ca5ad99c7dc19c1a73cde8961bb9db81f335af10255a9e59ea0df. No test/oracle changed. Coherent rebuild and affected native execution follow.

The first final-gallery attempt succeeded for all9 journeys, with complete provenance and zero changed pixels/identical PNGs in both closed pairs, at the original3fa6bb24 app. Because the dialog repair changes main, that gallery remains explicitly before this repair; a separate final-source capture will retain both observations. The SDK-free Release all-target build and all7 new pure fixture CTests pass, with216 registered tests and no SDL/VST3/MIDI SDK configured.

## Actual A001–A081 / final-source evidence checkpoint

81 distinct assignments dispatched,78 handoffs accepted; A079 VST3, A080 P1 runtime evidence and A081 main-consumer evidence reviews are active. All original worker identities and note hashes remain explicit.

The rebuilt final calibration consumer plus native MIDI replay and workspace replay pass 3/3 in 112.89 seconds. Together with the preceding8 current-app suites (and separately retained old-probe observation), this closes the locally required legacy-modal repair gates. Current mainf886b186, app7436d961 and calibration probea35e7702 retain their source identities. The unchanged95-method P1 source suite and frozen62 numerical gate pass 2/2 in 2.25 seconds;707 inputs remain stable before/after, with only main and the two P1Python files changed among original703. The actual numerical result is191 checks, not the tentative192 forecast: successful Audit.guard calls do not increment audit.checks; both patch stability checks still execute. No criterion was removed. Original269/272 remains failed and preserved.

Final gallery9/9 is independently admitted by A075 (1756checks,328identitypaths; both completeclosedpairs zerochanged/identicalPNG). A076 independently admits the final17-file relocated installed-guide workflows and exact canonical455byte Save. A078 admits SDK-free build isolation and7/7 newpurefixtures, explicitly without a full216test run. A077 independently admits the final55tests/46binaries/87sources strictCIinventory and fail-closed hash probes. Root added current recovery sections to AGENTS/PLAN/STATUS/NEXT_STEPS/LOG, updated README's actual gallery and stale browser-next-step descriptions, and retained original log/XML plus compact local-qualification/source-envelope reports. A final address/undefined build is refreshing both main consumers to qualify the restored maximum-event path; localleak limitation remains unchanged.

No new source commit/push or hosted results yet.19 additional actual workers, remaining admissions/recordintegrity, guarded publication, independent remote identity and source-specific terminalCI remain. Every physical/platform/accessibility/fidelity/rights/timing exit stays unwaived.

## Actual A001–A095 / final local admission checkpoint

95 actual distinct new workers have been dispatched; same-worker identity and
review follow-ups add no credit. A093 reviews current navigation, A094 owns final
record admission, and A095 owns final production/compatibility review. Root is
reconciling the ledger with actual dispatch identities and immutable notes before
strict closure; a missing recorded routing label is not invented.

A084 admits the final current-main ASan/UBSan diagnostic: 2/2 in 54.44 seconds,
browser input 8 methods/9 children and maximum MIDI CLI 23 methods/159 children.
Both execute app `221f654b`; the rebuilt probe `afdcbffc` is not executed by these
wrappers. Local leaks remain disabled, with the original tracing failure retained.
A092 independently admits all ten local XML batches,36 exact receipt hashes and
707 current source inputs, plus all165 compatibility files unchanged from base.
Original full269/272 and separate P1/main repairs retain distinct source identities.

A085 admits corrected developer-guide recovery order; root applied its two exact
optional clarifications with a reversible documentary receipt. A086 supplies the
actual-host protocol (all cases not_run); A087 admits the keyboard/AT claim boundary.
A088's failure census retains30 classified findings and196 hashed paths, explicitly
identifying unavailable original child/source bytes rather than reconstructing them.

The final operator-guide copy refresh passes:17 payload files, only the guide
changed, identical binary/scripts,70 build/generated/configuration inputs unchanged.
Both preceding configured-hash refusals remain; the second was root's attempt before
reconfiguration finished. The successful third install is copy-only, no new app run.
A089/A090/A091 admit static core/native/VST3 CI readiness, preserving6+6+4 jobs,
strict leaks, original guards and source/package rechecks. Hosted results remain
unobserved. Finish five remaining actual assignments, final integrity/strict record
checks, reviewed source publication and independent remote/terminal CI admission.

## All100 actual handoffs / candidate preservation decision

All100 distinct new workers have completed substantive assignments; root has read
and accepted all100 notes and verified their hashes. Follow-ups and older sessions
add no credit. The complete ledger retains99 recovered canonical routing names.
A087's original route was omitted from context recovery; its actual dispatch and
accepted original note (`2c90483d…`) remain recorded, with agent explicitly null.
The unchanged strict checker correctly fails on that missing field. The
[original strict refusal](reports/worker-strict-route-gap.json) is preserved;
no guessed route, substitute worker or lowered criterion is accepted.

The required documentary integrity gate passes41 methods /1CTest in6.44seconds.
A095/A096/A098/A099/A100 admit the final production boundary, metadata-only package
transition, practical quickstart, located evidence envelope and local candidate.
The verified659-member local evidence archive retains selected original/runtime
artifacts and concrete missing-byte limits; repository-backed code remains Git work.

Final main publication and session closure remain blocked by the A087 record gap.
Root is preserving reviewed work in a separately named candidate branch and draft
PR, under standing reversible-work authorization and AGENTS' blocked-work instruction.
A100 independently reviewed this distinction in a same-worker follow-up; its original
note remains unchanged. The [candidate decision](reports/candidate-preservation-decision.json)
is separate from A097's final-publication admission. Main stays unchanged; no merge,
automatic merge, release tag or closure claim is authorized by this preservation step.
The existing pull_request events can run all6core+6native+4VST3 jobs without changing
triggers or guards. Bind any outcome to its actual checkout/merge revision and
candidate/base identities; observe terminal outcomes, retain failures and do not retry
unchanged source merely for green. Candidate CI does not imply main qualification.

## First draft publication and separately qualified Windows corrections

The verified first draft candidate is `ecd89b5e30496375f458d07ec340bbfc6cb34b03`,
sole parent `fa48edad313f8f888b5a256147527496589ae179`. API and Git independently
verify all214 intended files and707 qualified inputs. Draft PR#1 tests synthetic
merge `058fb2f73cf5544a03670c00e810a38dd43cbd9e`, with the identical8,853-file tree
`430ea5288bc024d93beebc3673c82d9071eed408`. Main was not updated.

The first hosted attempt is now terminal. Core has4 successful jobs, Windows
215/216 with two missing-path diagnostic subtest failures, and one `macos-15`
cancellation without a runner or steps. VST3 has3 successful x86_64 jobs,22/22
executed CTests and47 validator passes per module; its fourth `macos-15` job
was also cancelled without execution. Native has3 successes (LinuxON/OFF and
strict), two failures (Windows compilation and Intel preset-raster30.06s/30s),
and a runner-less `macos-15` cancellation. Root independently observed all16 jobs
terminal at17:58:50UTC and retained the [complete original matrix](reports/first-candidate-ci.json):
10 successes,3 failures,3 cancellations. A090 admits strict55/55 with actual leak
checking,46 executable targets,87 inputs and final source/SDL rehash. Actual
cancelled-runner architecture and cancellation causes remain unestablished.

The [Windows corrections](WINDOWS_PORTABILITY.md) are exactly one explicit
Uint8 conversion and one test-only native-path expected string. A089/A090
independently admit source reversals and retained local executions:7/7 native
gates in205.81s and95-method P1 source CTest1/1 in2.13s. All five rebuilt GNU
Release replay artifacts are byte-identical;705/707 source inputs remain
unchanged relative to the first candidate. A100 independently reviews the
handoff and all100 unchanged note hashes. The separate Intel timing investigation
retains the full workload and30-second guard; Windows fixes are no timing repair.

Next: finish the compact original CI record and documentary integrity gate;
publish the reviewed changed candidate with a fresh expected branch head and no
force; independently verify its commit/tree/parent and actual PR merge; observe
all16 successor jobs at their own source. Keep every original failure, local
LSan limit, missing-report limit and cancelled execution. No unchanged-source
retry for green, timeout widening, automatic merge or release tag is admitted.
A087's canonical route is still missing, so final main/session closure remains
blocked; no further worker is counted for any follow-up.
