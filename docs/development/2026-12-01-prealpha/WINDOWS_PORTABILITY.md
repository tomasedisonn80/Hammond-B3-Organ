# Windows portability corrections after the first candidate

The first draft candidate is `ecd89b5e30496375f458d07ec340bbfc6cb34b03`.
GitHub tested synthetic PR merge `058fb2f73cf5544a03670c00e810a38dd43cbd9e`;
its complete tree `430ea5288bc024d93beebc3673c82d9071eed408` equals the
candidate tree. [Draft PR #1](https://github.com/tomasedisonn80/Hammond-B3-Organ/pull/1)
preserves this source. Main was not updated.

Two observed Windows failures led to the bounded corrections below. Their
original job logs, diagnostic archives and source identities remain retained.
The [local repair receipt](reports/windows-portability-local.json) and
[current input identities](reports/windows-portability-inputs.json) describe the
successor source. They do not replace the original failures or establish a new
Windows execution.

## SDL focus-event conversion

The first [Windows standalone job](https://github.com/tomasedisonn80/Hammond-B3-Organ/actions/runs/46702866686/job/142840912870)
failed during compilation. MSVC 19.44 reported C4244 for an implicit conversion
from `SDL_WindowEventID` to `Uint8` in `ScriptedInput.cpp`; the existing
warnings-as-errors policy made that C2220. Native acceptance, final source/SDK
reverification and relocated-package/smoke stages did not execute.

The correction adds `static_cast<Uint8>` around the unchanged focus-event
conditional. In pinned SDL 2.32.10, FocusGained is 12 and FocusLost is 13; both
fit the destination byte exactly. The
[independent source review](reports/windows-focus-conversion-review.json)
admits this one expression and its complete-source reversal. Event choice,
window identity, ordering, pointer ownership and error behavior remain the same.

Root reconfigured, waited for configuration to finish, rebuilt the replay
archive and coherently relinked its application, calibration probe and input
fixture. Under the retained GNU 14.2 Release configuration, all five artifacts
(object, archive and three executables) are byte-for-byte identical to their
preserved originals. This is a local compiler/build observation, not a claim
about Windows binaries or a new application capture.

Seven unchanged affected CTests passed in **205.81 seconds**: input replay,
browser input, native calibration, native MIDI replay, workflows, workspace
replay and replay boundaries. All 707 input hashes remained stable during the
run. The [log](reports/windows-focus-conversion-local.log) and
[XML](reports/windows-focus-conversion-local.xml) retain the executed selection.

## Missing-file diagnostic expectations

The first [Windows core job](https://github.com/tomasedisonn80/Hammond-B3-Organ/actions/runs/46702866533/job/142840913702)
built successfully and executed all 216 CTests: **215 passed and one failed**.
The 95-method P1 source suite reported two failing missing-patch subcases, both
at the final expected-error substring assertion. Earlier assertions already
confirmed refusal, no native launch, no commands and no accepted source.

The original two child report bodies were not retained: the test suppresses
printing and its temporary directories are cleaned on exit. The
[independent diagnosis](reports/windows-p1-path-diagnosis.md) therefore labels
Windows path spelling as a source-supported explanation; it does not reconstruct
or quote unavailable original exception text.

Only the missing-branch expectation changes:

```python
error = repr(str(Path(relative)))[1:-1]
```

This keeps the complete relative directory and filename, uses native path
separators and matches filename representation escaping. On POSIX it produces
the previous expected literal exactly. The production comparator, both mutation
loops, all 95 method names/signatures and all 277 assertion-call bodies are preserved.
The [original source identities](reports/windows-p1-source-identities.json)
retain the exact transition inputs.

The existing SDK-free P1 CTest passed **1/1**, containing **95 methods**, in
**2.13 seconds** (the method runner reports 1.655 seconds; JUnit rounds its suite
time to 2). All 707 input hashes remained stable. See the
[log](reports/windows-p1-path-local.log) and [XML](reports/windows-p1-path-local.xml).
This Linux execution does not establish the repaired Windows outcome.

## Qualification and publication boundary

The successor changes exactly two of the 707 qualified implementation/test/build
inputs: `ScriptedInput.cpp` and `test_compare_performance_plate.py`.
The other 705 inputs, all three workflows, dependencies, numerical criteria,
test inventories, warning policy and timeouts remain unchanged. The current
application and calibration probe retain their earlier binary identities, so
the original gallery and installed-use observations remain dated evidence for
those same executable bytes; no new display, device or DAW journey is implied.

The [first candidate CI record](reports/first-candidate-ci.json) retains all16
terminal original jobs:10 successes,3 failures and3 cancellations. Alongside the
two Windows failures, Intel standalone passes90/91 CTests and times out in the
preset raster at30.06seconds under its unchanged30-second guard. The strict native
job passes55/55 with leaks enabled,46 executable targets,87 source inputs and an
executed final source/SDL recheck. These original-source results do not qualify
the changed successor or erase the Intel failure.

The [independent Intel timing review](reports/intel-preset-timing-review.txt)
leaves the timeout unresolved. CTest already uses --parallel1, so adding
RUN_SERIAL would not remove any observed sibling overlap. All256 complete paints,
272 full-frame readbacks and existing assertions remain required; the empty failed
output identifies no completed-case count or hotspot. Further work needs bounded
profiling on the actual target configuration while preserving the workload and
guard. The Windows corrections provide no timing repair.

Root independently observed every original job terminal before preparing the
changed successor. Its new hosted jobs must be assessed independently at their
actual tested revision; no unchanged-source retry or guard change is admitted.

All 100 actual worker handoffs and immutable note hashes remain. The unrecovered
A087 canonical route still fails the unchanged strict record checker. This is a
draft preservation/review path, not final main publication, a closed session or
a signed release. Cancelled `macos-15` jobs have runner ID 0 and no steps; their actual architecture and platform execution are unobserved.
Actual host/device/display/accessibility, callback retirement/deadlines,
connected effects and measured fidelity retain their separate open gates.
