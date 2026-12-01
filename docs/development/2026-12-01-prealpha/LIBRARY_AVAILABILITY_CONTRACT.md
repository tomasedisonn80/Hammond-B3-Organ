# Library control basis and Save availability contract

Contract: `standalone-library-availability-v1`, 1 December 2026, A004.
Frozen implementation input for independent review and root admission; this
document reports no implementation or executed acceptance. Source inspected:
`fa48edad313f8f888b5a256147527496589ae179`.

This additive projection implements step 1 of the
[native integration plan](../../design/LIBRARY_NATIVE_INTEGRATION_NEXT.md).
The [model design](../../LIBRARY_MODEL_DESIGN.md),
[named-library contract](../../REGISTRATION_LIBRARY_CONTRACT.md) and existing
[LibraryModel](../../../apps/standalone/LibraryModel.cpp) receipt rules remain
authoritative. Native lifecycle wiring, startup restoration and browser work
remain separately assigned implementation and acceptance.

## 1. Exact additive public API

Add these main-thread copied types to
[LibraryModel.h](../../../apps/standalone/LibraryModel.h), after `LibraryOutcome`:

```cpp
enum class LibraryControlBasisPhase : std::uint8_t {
    None, Unsubmitted, AwaitingAcknowledgment, Proved, Invalid
};

struct LibraryControlBasisView {
    LibraryControlBasisPhase phase{LibraryControlBasisPhase::None};
    std::uint64_t desired_revision{};
    std::uint64_t submitted_sequence{};
};

struct LibrarySaveAvailability {
    bool available{false};
    LibraryOutcome outcome{LibraryOutcome::None};
    std::string reason;
};
```

Append these fields to `LibraryView`, preserving all existing fields:

```cpp
LibraryControlBasisView control_basis;
LibrarySaveAvailability save_new_availability;
```

`LibraryModel::view() const` computes both values from its existing owned state.
No new mutating API, receipt ID, clock, Session read, I/O or browser-owned proof
is introduced. Full controls, original guards and reference baselines stay
private. The existing model identity and two-second budget remain unchanged.

| `control_basis.phase` | Meaning and identities |
| --- | --- |
| `None` | No control basis exists; both numbers are zero. Constructor/default observations never create one. |
| `Unsubmitted` | Latest recorded whole-control intention; its nonzero desired revision and sequence zero. This includes stopped staged Load with no post. |
| `AwaitingAcknowledgment` | Existing internal `Awaiting` phase; latest revision and its accepted nonzero sequence. This phase alone does not assert a valid original observation. |
| `Proved` | Existing internal `Proved` phase; the exact revision/sequence whose original control proof succeeded. Freshness and current Save eligibility remain separate. |
| `Invalid` | Existing retained invalid basis; retain its revision and any assigned sequence for diagnosis. Its phase cannot become Proved through a later matching or unrelated publication. |

Map the existing internal phase directly. Do not infer it from
`controls_pending`, actual-value equality or `current_reference`. A new valid
intention replaces the basis and has a new revision even when values are equal.
`controls_pending` retains its current Unsubmitted/Awaiting meaning. A proved
basis is independent of a named receipt: a later basis proof does not reopen a
terminal Unconfirmed, Cancelled, Rejected or Superseded operation.

## 2. Read-only Save-request availability

`save_new_availability.available` means that a **new Save request** can pass the
model's current non-time admission predicates. It is advisory for presentation;
it is neither storage readiness nor commit permission. Every produced model
view has `available == (outcome == LibraryOutcome::Accepted)` and a nonempty
reason bounded by `kRegistrationLibraryMaxDiagnosticBytes` (256 bytes). Reuse
existing request diagnostics; callers branch on the outcome, not diagnostic text.

Factor a single const admission evaluator inside `LibraryModel::Impl` and use
it for both the projection and `request_save_new` after that request's existing
time check and fresh `update`. Preserve the following first-failure order:

| Order | Refusal predicate | Outcome / existing diagnostic meaning |
| --- | --- | --- |
| 1 | Any active named operation, including authorized Saving awaiting its result | `Busy`: operation already in progress |
| 2 | `mutations_exhausted` | `Exhausted`: named tracking exhausted |
| 3 | Stale or incomplete catalog | `CatalogUnavailable`: refresh before saving |
| 4 | Invalid final literal name or scope | `InvalidInput`: valid portable name and scope required |
| 5 | Candidate count at 128 or directory-item count at 512 | `CatalogUnavailable`: no capacity |
| 6 | ASCII-fold-equivalent name in the same scope in any admitted row | `InvalidInput`: name/scope already exists, including disabled or ambiguous rows |
| 7 | Latest observation is not fresh | `SnapshotUnavailable`: fresh Session snapshot unavailable |
| 8 | No prepared actual controls | `NoAudio`: prepared controls required |
| 9 | Recovery/rejected/discard counters cannot be captured unsaturated | `Exhausted`: counters cannot authorize Save |
| 10 | Original basis fails the exact predicates below | `NoAcknowledgedControls`: no valid submitted or proved basis |
| 11 | No next operation ID is issuable | `Exhausted`: named operation IDs exhausted |

The accepted basis must have a valid original pre-post observation, a nonzero
submitted sequence, matching latest desired revision and complete desired
controls, and one of:

- **Awaiting:** the actual Session is running and its original
  recovery/rejected/discard/submission-failure guards still match.
- **Proved:** the existing `proved_now` predicate succeeds: prepared actual
  controls, publication newer than the original pre-post publication, both
  resolved and last-applied sequence coverage, exact actual/desired controls,
  and the same desired revision.

For acceptance, expose the existing positive reason: Awaiting uses
`Save awaits the original control acknowledgment`; Proved uses
`Acknowledged controls are ready to save`. Do not add an audio-command-enabled
requirement to Save; the existing Save predicates differ from Recall's dispatch
gate. A complete MissingDirectory catalog is admissible, subject to the other
guards and subsequent storage checks.

Calling `view()` must not change action diagnostics, freshness, basis, receipt,
timeouts, counters, catalog state or exhaustion state. In particular, row 11
reports exhaustion without consuming an ID or calling `exhausted()`. A real
request retains the existing exhaustion side effects at that existing boundary.
Do not prematurely refuse merely because the desired-revision, failure-revision
or catalog-generation counter has reached its last issuable value. Save consumes
no desired revision; post-save catalog-generation reservation still occurs only
in `take_save_intent`. The existing last-generation test accepts the request and
then refuses that effect reservation, which this additive change must preserve.

The view accepts no time/read arguments and neither refreshes state nor advances
time. The adapter continues to observe before painting. Activation always calls
`request_save_new` with its own fresh read and monotonic time; regressing time,
deadline overflow or a new observation can change the result. An accepted
Awaiting request cannot release storage until proof. Each effect acquisition and
final authorization still requires its own fresh read and the full receipt
checks. Known catalog availability does not replace the storage helper's fresh
capacity/collision/protected-path admission or atomic create-only publication.

## 3. Fresh post-Start proof

Keep lifecycle and proof semantics unchanged. Every real Stop/Start/Prepare
notification invalidates an unproved basis and cancels uncommitted named waits;
Prepare also invalidates proved bases. A pre-Start queued restore can apply
successfully after Start while its library basis remains Invalid. Matching
actual values, a resolved UiModel Pending flag, a later note sequence or a
cached read cannot repair it.

The separately assigned native adapter must follow this order:

1. Retain immutable startup/restart restore controls; report real Prepare and
   the existing paused restore's actual token/result in order.
2. On successful Start, report Start immediately, then read and observe a fresh
   valid running snapshot **before** issuing a new control token. This also
   consumes the observed stopped-to-running backstop transition before the new
   token exists. Preserve the native plan's accepted-restore/failure guards.
3. Publish one ordinary post-Start whole-control intention using the existing
   baseline-preserving `UiModel::recall_controls` helper. Register it once and
   report its actual post once. Record its new desired revision and nonzero
   accepted sequence as the outstanding restore identity. This is not a named
   Recall and creates no selected/current library reference.
4. Clear that restore's unresolved gate only when a later admitted fresh view
   has `observation_fresh`, `control_basis.phase == Proved` and **both** numbers
   equal that recorded identity. The model requires a newer coherent publication,
   resolved and applied sequence coverage, unchanged original guards and exact
   desired/actual controls. No sequence-only shortcut may stand in for this.
5. A newer running control intent explicitly supersedes the restore; never replay
   its old controls afterward. Preserve a newer stopped Load's separate staging
   identity. Failed read/post/start leaves the gate unresolved with the actual
   diagnostic; no automatic reassertion loop or invented token/result is allowed.

The adapter combines its unresolved startup/stopped-Load gate with
`save_new_availability.available`. That application-owned staging gate is not
inferred from the copied basis alone. This projection does not grant the model
authority to replay or discard application staging. A later explicit valid edit
or named Recall can establish a new control basis under the existing rules.

## 4. Stopped-proved semantics and commit boundary

Stop/Start **without Prepare** may retain a previously proved unchanged basis.
The lifecycle hook clears freshness; a new Save must obtain a fresh prepared
snapshot. It may be stopped with dispatch disabled. A fresh same-publication
read of an already proved copy is sufficient; it is not sufficient to newly
prove an Awaiting basis. Unprepared defaults, unsubmitted stopped Load,
discarded/unproved copies and any Prepare-invalidated basis remain unavailable.

A proved past copy can survive an unrelated later failure for a **new** Save if
the current controls still equal it and current counters are capturable. The new
receipt captures those current guards. An existing uncommitted Save rejects
changed guards; the availability projection must not revive it or recapture its
guards. `Proved` alone never grants commit permission.

Keep `take_save_intent` once-only, `authorize_save` once-only and the final fresh
authorization as the control-state linearization point. No event pump, post or
asynchronous continuation may intervene before synchronous storage completion.
Already-authorized Saving remains Busy until the actual result; later changes
cannot undo a committed copy. Keep SavedWithWarning, explicit retry, protected
paths, scope meanings and the independent legacy saved baseline unchanged.

## 5. Required implementation admission

Add focused model assertions and extend existing real-Session/roundtrip coverage;
retain every earlier test and its original criteria. Root owns builds and execution.

| Case | Required observation |
| --- | --- |
| Constructor/default; valid staged intent; failed pre-post read | None/Unsubmitted/Awaiting identities are truthful; no absent original proof becomes Save-capable. |
| Valid delayed and equal-value controls | New revisions/sequences; Awaiting can admit a request; no effect before full proof; Proved exposes the exact pair. |
| Pre-Start restore actually applies | Start invalidates the old pair; Save remains unavailable; a fresh post-Start pair alone becomes Proved. |
| Stop/Start/Prepare and stopped Save | Freshness clears; proved Stop/Start copy can save after a fresh prepared read; same-publication stopped authorization succeeds; Prepare and pending/staged cases fail closed. |
| Every refusal and multiple simultaneous failures | Outcome/reason follow section 2 order; request/projection agree on identical admitted state with valid time; scope-specific collision and capacity boundaries retained. |
| View purity and bounds | Repeated views mutate no state; snapshots of previously returned views remain owned copies; ID-limit projection does not latch exhaustion; actual request/effect retains existing exhaustion behavior. |
| Failure, newer equal intent, timeout, malformed/stale/failed read | No invalid basis or terminal receipt resurrects; unrelated note sequence cannot prove controls; freshness/revision/sequence remain distinguishable. |
| Saving/authorization | Busy through result; one effect and permission; existing fresh final read, committed-warning and legacy-baseline tests stay intact. |

All 47 parameter identities, `B3CONTROLS4`/readers 1–3, UUIDs, 91 shared
free-running sources, four banks, 147 playing keys, 24 presets, 68 ordinary
controls, note ownership and musical histories remain unchanged; Engine remains
nominal and dry. This model projection changes no M0–M9 exit, earlier failure,
timeout/threshold or historical owner evidence. Native browser/device journeys,
physical fidelity, accessibility, callback deadlines/retirement, signed release
and literal whole-interface 1:1 remain separately required and unwaived.
