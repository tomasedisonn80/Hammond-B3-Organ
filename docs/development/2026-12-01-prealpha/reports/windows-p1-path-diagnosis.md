# A089 — Original Windows P1 failure and bounded repair admission

Source: candidate `ecd89b5e30496375f458d07ec340bbfc6cb34b03`, executed PR merge
`058fb2f73cf5544a03670c00e810a38dd43cbd9e`, common tree
`430ea5288bc024d93beebc3673c82d9071eed408`. Original core run `46702866533`,
attempt one, Windows job `142840913702`, artifact `15516589227`.

## Observed failure

Configure, all-target compilation and required discovery succeeded. Full CTest
executed 216 cases: 215 passed, one failed, zero skipped/disabled, 332.27 seconds.
The sole failed CTest is `python_test_compare_performance_plate`. Its 95-method
source suite reports two failing subtests in
`BrowserUiModelSourceTransitionTests.test_execute_refuses_each_patch_identity_failure_before_any_native_launch`:
`ui_model_recall_patch/missing` and `ui_model_browser_patch/missing`.
Both tracebacks reach the final `expected_error in failure["detail"]` assertion
in `execute_refusal`. Inspection of the exact committed helper establishes that
`launch.assert_not_called()`, status 1, `passed == false`, empty commands and
null UiModel admission already passed. The changed-patch variants did not fail.
The Windows Unicode-generator stage was skipped after the CTest failure.

The complete job log, original ZIP, CTest XML and LastTest log retain the original
failure. **The two child `report.json` bodies are absent from the artifact.**
The test suppresses comparator printing and its `TemporaryDirectory` closes on
assertion exit. No actual original failure-detail string is recoverable here.

## Source-supported diagnosis

The missing branch sets `error = relative`, a forward-slash repository literal.
The comparator calls `pin_ui_model_sources` → `pin_input` → `identity`, whose
first operation is `Path(path).resolve(strict=True)`. Its outer handler records
`f"{type(error).__name__}: {error}"`. Native Windows path separators and filename
representation escaping make the unchanged POSIX spelling an unsuitable expected
substring. This is a source-supported explanation consistent with both observed
failures; the original exception bytes and exact Windows exception code remain
unobserved.

## Minimal admitted proposal

Change only the missing branch's expected string to:

```python
error = repr(str(Path(relative)))[1:-1]
```

This retains the complete directory-and-filename identity. It yields the original
literal unchanged on POSIX and native, representation-escaped separators on
Windows. Do not reduce the check to a basename, omit the error assertion, accept
arbitrary refusal, normalize comparator output or alter production handling.
Preserve all 95 methods, both patch/mutation loops, every helper assertion,
source identities, numerical criteria and guards. The comparator needs no change.

**Admit this bounded test-only proposal for root's implementation and subsequent
qualification.** No repair or project test ran in this review; it does not turn
the original Windows failure into a pass. Retain current attempt outcomes and
wait for all original jobs to be terminal before another same-ref publication.

Original committed test/comparator/patch bytes and SHA-256 identities are retained
in `windows-p1-source-identities.json`; formatting examples there are synthetic
path renderings, explicitly not reconstructed original exception details. The
accepted repository note A089 is unchanged; this follow-up adds no worker credit.
