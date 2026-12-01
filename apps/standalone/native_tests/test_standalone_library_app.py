#!/usr/bin/env python3
"""Named-library journeys through the actual standalone SDL application.

HAMMOND_STANDALONE_EXECUTABLE must name an already built native executable.
Each process uses explicit SDL dummy drivers and private library, legacy-state,
diagnostics and input-script paths. Literal state3/state4 controls and complete
saved bytes are independent oracles. Only test-side JSON schemas, replay-text
builders and literal fixtures are shared; no production parser/model is used.

Scripts declare 750--1900 ms, with the established nine-second child deadline.
Checks follow copied receipts and acknowledged sequence coverage rather than
assuming a callback occurs at a particular replay timestamp. Dummy SDL does
not qualify a hardware device, native input, or a callback deadline.
"""

from __future__ import annotations

from contextlib import contextmanager
from copy import deepcopy
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest

from test_standalone_app import (
    LIBRARY_SCHEMA, SCHEMA, assert_no_midi_input, assert_presentation,
    assert_schema, reject_nonfinite, unique_object,
)
from test_standalone_midi_replay import UI_REPLAY_SCHEMA, replay_schema
from test_standalone_workflows import (
    FIXED_CONTROLS, FIXED_STATE, INITIAL_CONTROLS, INITIAL_STATE,
    click, diagnostic_excerpt, replay, tap,
)


PROCESS_TIMEOUT = 9.0
REGISTRATION = "Registration"
PERFORMANCE = "Performance - current controls"
SIZE = (960, 700)
JOURNEY_DURATION_MS = {
    "startup": 750,
    "save-new": 1400,
    "cold-preview": 900,
    "collision": 1300,
    "distinct-scope": 1400,
    "selection": 1500,
    "registration-recall": 1400,
    "performance-recall": 1400,
    "reopen-refresh": 1900,
    "close-save": 1400,
    "close-recall": 1400,
}

# Independent canonical output for the legacy state3 fixture. Its noncanonical
# input bytes must remain untouched even when this state4 copy is saved by name.
INITIAL_CANONICAL = b"""B3CONTROLS4
registration_catalog atlas-chapel-nominal-v1 sha256 c9f1dd2d4287448325834f66f3998f4c32a41f84bc7ec7216e7b72ebcbf722cf
expression 0.375
percussion enabled 1 harmonic third volume soft decay fast
pedal drawbars 2 7
manual upper selected A fixed_registration none route_enabled 0
bank A 0 1 2 3 4 5 6 7 8
bank B 8 7 6 5 4 3 2 1 0
manual lower selected B fixed_registration none route_enabled 1
bank A 1 3 5 7 0 2 4 6 8
bank B 8 6 4 2 0 7 5 3 1
end
"""

# A literal click on Upper preset B reconnects its remembered B bank. This
# changes the legacy dirty comparison before named Save, without changing any
# drawbar, expression, pedal, percussion, or Lower field.
EDITED_CONTROLS = deepcopy(INITIAL_CONTROLS)
EDITED_CONTROLS.update(selected_banks=[1, 1], route_enabled=[True, True],
                       preset_selections=[11, 11])
EDITED_CANONICAL = b"""B3CONTROLS4
registration_catalog atlas-chapel-nominal-v1 sha256 c9f1dd2d4287448325834f66f3998f4c32a41f84bc7ec7216e7b72ebcbf722cf
expression 0.375
percussion enabled 1 harmonic third volume soft decay fast
pedal drawbars 2 7
manual upper selected B fixed_registration none route_enabled 1
bank A 0 1 2 3 4 5 6 7 8
bank B 8 7 6 5 4 3 2 1 0
manual lower selected B fixed_registration none route_enabled 1
bank A 1 3 5 7 0 2 4 6 8
bank B 8 6 4 2 0 7 5 3 1
end
"""

# Every stored category differs from the legacy fixture. In particular, the
# cancelled Lower manual still retains fixed G# and remembered bank A. The
# Registration oracle changes only expression; Performance restores all fields.
LIBRARY_STATE = b"""B3CONTROLS4
registration_catalog atlas-chapel-nominal-v1 sha256 c9f1dd2d4287448325834f66f3998f4c32a41f84bc7ec7216e7b72ebcbf722cf
expression 0.75
percussion enabled 0 harmonic second volume normal decay slow
pedal drawbars 6 1
manual upper selected B fixed_registration F# route_enabled 1
bank A 8 6 4 2 0 1 3 5 7
bank B 7 5 3 1 0 2 4 6 8
manual lower selected A fixed_registration G# route_enabled 0
bank A 2 4 6 8 1 3 5 7 0
bank B 0 7 5 3 1 8 6 4 2
end
"""
LIBRARY_CONTROLS = {
    "manual_drawbars": [
        [[8, 6, 4, 2, 0, 1, 3, 5, 7], [7, 5, 3, 1, 0, 2, 4, 6, 8]],
        [[2, 4, 6, 8, 1, 3, 5, 7, 0], [0, 7, 5, 3, 1, 8, 6, 4, 2]],
    ],
    "selected_banks": [1, 0], "fixed_registrations": [6, 8],
    "preset_selections": [6, 0], "route_enabled": [True, False],
    "expression": 0.75, "pedal_drawbars": [6, 1],
    "percussion": {"enabled": False, "harmonic": 0, "volume": 0, "decay": 0},
}
REGISTRATION_CONTROLS = deepcopy(LIBRARY_CONTROLS)
REGISTRATION_CONTROLS["expression"] = 0.375


def text_event(at_ms: int, text: str) -> tuple[int, str]:
    """Encode a literal SDL text event; this is not a control-state serializer."""
    encoded = text.encode("ascii")
    if not 1 <= len(encoded) <= 31:
        raise ValueError("A fixture text event must fit SDL's 31-byte payload")
    return at_ms, "text_hex " + encoded.hex()


def browser_tabs(at_ms: int, count: int) -> list[tuple[int, str]]:
    return [event for index in range(count)
            for event in tap(at_ms + 35 * index, "Tab")]


def name_and_save_events(name: str, *, modifier: str = "ctrl",
                         performance: bool = False) -> list[tuple[int, str]]:
    events = tap(300, "R", modifier) + tap(380, "Tab")
    events += [text_event(450, name)] + tap(520, "Return")
    # Name Enter must not invoke a default Save or Recall.
    events += tap(580, "Tab")
    if performance:
        events += tap(630, "Right")
    events += tap(700, "Tab") + tap(800, "Return")
    return events


@dataclass(frozen=True)
class LibraryRun:
    data: dict
    state_bytes: bytes
    library_files: dict[str, bytes]
    library_path: Path
    library_present: bool
    elapsed: float

    @property
    def before(self) -> dict:
        return self.data["library"]["before_shutdown"]

    @property
    def states(self) -> list[dict]:
        return [item["state"] for item in self.data["library"]["observations"]]


class NativeLibraryAppAcceptance(unittest.TestCase):
    invocations = 0

    @classmethod
    def setUpClass(cls) -> None:
        configured = os.environ.get("HAMMOND_STANDALONE_EXECUTABLE", "")
        if not configured:
            raise RuntimeError("HAMMOND_STANDALONE_EXECUTABLE is required; build the native app first")
        cls.executable = Path(configured).resolve(strict=True)
        if not cls.executable.is_file() or not os.access(cls.executable, os.X_OK):
            raise RuntimeError(f"Required native application is not executable: {cls.executable}")
        print("Library journey executable SHA-256: "
              + hashlib.sha256(cls.executable.read_bytes()).hexdigest(), flush=True)

    @classmethod
    def tearDownClass(cls) -> None:
        print(f"Actual native library subprocesses: {cls.invocations}", flush=True)

    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="hammond-native-library-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.run_count = 0

    @contextmanager
    def journey(self, label: str, events: list[tuple[int, str]], *,
                entries: dict[str, bytes] | None = None,
                library_path: Path | None = None):
        """Run once; preserve bounded diagnostics if a later oracle fails."""
        self.run_count += 1
        directory = self.root / f"run-{self.run_count}-{label}"
        directory.mkdir()
        state_path = directory / "legacy controls.b3controls"
        input_path = directory / "library input.b3ui"
        diagnostics_path = directory / "diagnostics.json"
        if library_path is None:
            library_path = directory / "registration library"
        else:
            library_path.relative_to(self.root)  # Reopening stays inside this test's private tree.
            self.assertIsNone(entries, "A cold reopen must use the actual previously saved files")
        if entries is not None:
            library_path.mkdir()
            for name, payload in entries.items():
                (library_path / name).write_bytes(payload)
        initial_library = ({path.name: path.read_bytes() for path in library_path.iterdir()}
                           if library_path.exists() else {})
        duration = JOURNEY_DURATION_MS[label]
        source = replay(duration, events)
        state_path.write_bytes(INITIAL_STATE)
        input_bytes = source.encode("ascii")
        input_path.write_bytes(input_bytes)
        environment = os.environ.copy()
        environment.update(SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy")
        started = time.monotonic()
        self.__class__.invocations += 1
        try:
            process = subprocess.run(
                [str(self.executable), "--library", str(library_path),
                 "--state", str(state_path), "--input-script", str(input_path),
                 "--diagnostics", str(diagnostics_path),
                 "--width", str(SIZE[0]), "--height", str(SIZE[1])],
                cwd=directory, env=environment, stdin=subprocess.DEVNULL,
                capture_output=True, encoding="utf-8", errors="strict",
                timeout=PROCESS_TIMEOUT, check=False,
            )
        except subprocess.TimeoutExpired as error:
            self.fail(f"{label} exceeded the unchanged {PROCESS_TIMEOUT}s child guard: {error}\n"
                      + diagnostic_excerpt(diagnostics_path))
        elapsed = time.monotonic() - started
        self.assertEqual(process.returncode, 0,
                         f"{label}: exit={process.returncode}; observed wall={elapsed:.3f}s\n"
                         f"stdout: {process.stdout}\nstderr: {process.stderr}\n"
                         + (diagnostic_excerpt(diagnostics_path) if process.returncode else ""))
        self.assertEqual(process.stderr, "", f"{label}: unexpected application error")
        self.assertTrue(diagnostics_path.is_file(), "The successful app must write requested diagnostics")
        data = json.loads(diagnostics_path.read_text(encoding="utf-8"),
                          object_pairs_hook=unique_object, parse_constant=reject_nonfinite)
        try:
            first_action_ms = min((at_ms for at_ms, _ in events), default=duration)
            self.assert_common(data, duration, len(events), first_action_ms, state_path, library_path)
            self.assertEqual(input_path.read_bytes(), input_bytes, "Replay input was modified")
            self.assertEqual(state_path.read_bytes(), INITIAL_STATE,
                             "Named operations must preserve the exact noncanonical legacy file")
            present = library_path.exists()
            files = {}
            if present:
                self.assertTrue(library_path.is_dir())
                for path in library_path.iterdir():
                    self.assertTrue(path.is_file(), f"Unexpected storage residue: {path.name}")
                    self.assertFalse(path.is_symlink(), f"Unexpected library symlink: {path.name}")
                    files[path.name] = path.read_bytes()
            for name, payload in initial_library.items():
                self.assertEqual(files.get(name), payload, f"Existing entry changed: {name}")
            expected_children = {state_path.name, input_path.name, diagnostics_path.name}
            if present and library_path.parent == directory:
                expected_children.add(library_path.name)
            self.assertEqual({path.name for path in directory.iterdir()}, expected_children,
                             "The app left an unexpected output or staging artifact")
            yield LibraryRun(data, state_path.read_bytes(), files, library_path, present, elapsed)
        except (AssertionError, KeyError, TypeError, ValueError) as error:
            raise AssertionError(f"{label}: {type(error).__name__}: {error}\n"
                                 + diagnostic_excerpt(data)) from error

    def assert_common(self, data: dict, duration: int, event_count: int, first_action_ms: int,
                      state_path: Path, library_path: Path) -> None:
        schema = dict(SCHEMA)
        schema["library"] = LIBRARY_SCHEMA
        schema["replay"] = replay_schema(data["replay"], UI_REPLAY_SCHEMA)
        assert_schema(self, data, schema)
        assert_no_midi_input(self, data)
        assert_presentation(self, data)
        self.assertEqual(data["schema_version"], 3)
        self.assertEqual(data["application"], "hammond_standalone")
        self.assertEqual(data["state_path"], str(state_path))
        self.assertEqual(data["errors"], {"count": 0, "last": ""})
        runtime, audio, session = data["runtime"], data["audio"], data["session"]
        self.assertEqual(runtime["video_driver"], "dummy")
        self.assertEqual(runtime["renderer"], "software")
        self.assertEqual((runtime["window_width"], runtime["window_height"]), SIZE)
        self.assertEqual((runtime["drawable_width"], runtime["drawable_height"]), SIZE)
        self.assertGreater(runtime["rendered_images"], 0)
        self.assertEqual(audio["driver"], "dummy")
        self.assertTrue(audio["open_before_shutdown"])
        self.assertTrue(audio["running_before_shutdown"])
        self.assertGreater(audio["callback_count"], 0)
        self.assertGreater(audio["rendered_frames"], 0)
        for field in ("render_failures", "format_failures", "overrange_failures", "overrange_samples",
                      "nonfinite_failures", "nonfinite_samples"):
            self.assertEqual(audio[field], 0, field)
        self.assertEqual(audio["last_render_status"], "ok")
        self.assertTrue(session["snapshot_available"])
        self.assertTrue(session["prepared"])
        self.assertFalse(session["running_after_shutdown"])
        self.assertFalse(session["held_after_shutdown"])
        self.assertGreater(session["frame_clock"], 0)
        for field in ("recovery_count", "queue_overflows", "rejected_commands", "fault_flags"):
            self.assertEqual(session[field], 0, field)
        # Joined shutdown may discard its one redundant ReleaseUiNotes. It is
        # not an allowance for a discarded scripted control or a missing recall.
        self.assertGreaterEqual(session["discarded_commands"], 0)
        self.assertLessEqual(session["discarded_commands"], 1)
        self.assertFalse(data["smoke"]["requested"])
        self.assertFalse(data["smoke"]["note_on_sent"])
        self.assertFalse(data["smoke"]["note_off_sent"])

        replayed = data["replay"]
        for field in ("completed", "delivered", "passed", "final_acknowledged",
                      "snapshot_available_before_shutdown", "session_running_before_shutdown"):
            self.assertTrue(replayed[field], field)
        self.assertEqual(replayed["duration_ms"], duration)
        self.assertEqual(replayed["scheduled_events"], event_count)
        self.assertEqual(replayed["pushed_events"], event_count)
        self.assertEqual(replayed["device_starts"], 1)
        self.assertEqual(replayed["observation_capacity"], 512)
        self.assertFalse(replayed["observations_truncated"])
        self.assertFalse(replayed["ui_observations_truncated"])
        self.assertFalse(replayed["controls_pending_before_shutdown"])
        self.assertFalse(replayed["save_pending_before_shutdown"])
        self.assertEqual(replayed["accepted_note_on_commands"], 0)
        self.assertEqual(replayed["accepted_note_off_commands"], 0)
        self.assertTrue(replayed["observations"])
        for item in [*replayed["observations"], replayed["before_shutdown"]]:
            self.assertEqual(item["manual_notes"], [[], []])
            self.assertEqual(item["pedal_ids"], [])
        applied = replayed["before_shutdown"]
        self.assertGreaterEqual(applied["resolved_sequence"], replayed["last_submitted_sequence"])
        self.assertGreaterEqual(applied["last_applied_sequence"], replayed["last_submitted_sequence"])

        library = data["library"]
        self.assertEqual(library["model"], "standalone-library-model-v1")
        self.assertEqual(Path(library["root"]), library_path.resolve())
        self.assertTrue(library["root_resolved"])
        self.assertEqual(library["root_reason"], "")
        self.assertEqual(library["observation_capacity"], 512)
        self.assertFalse(library["observations_truncated"])
        self.assertTrue(library["observations"])
        self.assertLessEqual(len(library["observations"]), 512)
        self.assertGreaterEqual(library["last_storage_microseconds"], 0)
        self.assertGreaterEqual(library["maximum_storage_microseconds"], library["last_storage_microseconds"])
        previous_elapsed = 0
        counters = ("submission_results", "control_intents", "control_posts", "submission_failures",
                    "prepare_notifications", "start_notifications", "stop_notifications",
                    "save_effects", "save_authorizations", "save_completions")
        previous = dict.fromkeys(counters, 0)
        for item in library["observations"]:
            self.assertGreaterEqual(item["elapsed_ms"], previous_elapsed)
            previous_elapsed = item["elapsed_ms"]
            state = item["state"]
            for field in counters:
                self.assertGreaterEqual(state[field], previous[field], field)
            previous = state
            self.assertLessEqual(state["save_authorizations"], state["save_effects"])
            self.assertLessEqual(state["save_completions"], state["save_effects"])
            self.assertFalse(state["mutations_exhausted"])
            self.assertEqual(state["submission_failures"], 0)
            availability = state["model_save_availability"]
            self.assertEqual(availability["available"], availability["outcome"] == "accepted")
            self.assertTrue(availability["reason"])
            self.assertLessEqual(len(availability["reason"].encode("utf-8")), 256)
            if state["native_text_input_active"]:
                self.assertTrue(state["open"])
                self.assertEqual(state["focus"], "name")
                self.assertTrue(state["window_input_active"])

        before, final = library["before_shutdown"], library["final"]
        self.assertIsNotNone(before, "A pre-cleanup library copy is required")
        self.assertEqual((before["prepare_notifications"], before["start_notifications"],
                          before["stop_notifications"]), (1, 1, 0))
        self.assertEqual((final["prepare_notifications"], final["start_notifications"],
                          final["stop_notifications"]), (1, 1, 1))
        self.assertTrue(before["commands_enabled"])
        self.assertFalse(final["commands_enabled"])
        self.assertFalse(before["restore"]["pending"])
        self.assertIsNone(before["restore"]["controls"])
        self.assertFalse(before["controls_pending"])
        self.assertTrue(before["observation_fresh"])
        self.assertEqual(before["control_basis"]["phase"], "proved")
        # SDL may deliver initial Hidden/FocusLost notifications before the
        # first scripted action. Their genuine ReleaseUiNotes posts belong to
        # startup, even with no notes held. Anchor the no-sound browser oracle
        # after those observed native transitions, without guessing their count
        # across platforms or allowing additional releases during browsing.
        bootstrap = [item["state"] for item in library["observations"]
                     if item["elapsed_ms"] < first_action_ms]
        self.assertTrue(bootstrap, "A copied pre-action native state is required")
        baseline = bootstrap[-1]
        noncontrol_submissions = baseline["submission_results"] - baseline["control_posts"]
        self.assertGreaterEqual(noncontrol_submissions, 0)
        for state in [*[item["state"] for item in library["observations"]
                        if first_action_ms <= item["elapsed_ms"] < duration], before]:
            self.assertEqual(state["submission_results"] - state["control_posts"],
                             noncontrol_submissions,
                             "Browsing must not create a release or other sound command")
        for field in ("control_intents", "control_posts", "save_effects",
                      "save_authorizations", "save_completions"):
            self.assertEqual(final[field], before[field], "Shutdown must not retry a named operation")
        self.assertEqual(final["operation"], before["operation"])

    def assert_controls(self, run: LibraryRun, expected: dict, *, dirty: bool) -> None:
        self.assertEqual(run.data["controls"], expected)
        self.assertEqual(run.data["replay"]["before_shutdown"]["controls"], expected)
        self.assertEqual(run.data["replay"]["desired_controls_before_shutdown"], expected)
        self.assertEqual(run.before["desired_controls"], expected)
        self.assertEqual(run.before["actual_controls"], expected)
        self.assertEqual(run.before["legacy_dirty"], dirty)

    def assert_posts(self, run: LibraryRun, additional: int) -> None:
        # One unsubmitted file intention, one real paused restore, and one new
        # post-Start restore. Named Recall contributes one token and one post.
        self.assertEqual(run.before["control_intents"], 3 + additional)
        self.assertEqual(run.before["control_posts"], 2 + additional)

    def assert_storage_counts(self, run: LibraryRun, count: int) -> None:
        for field in ("save_effects", "save_authorizations", "save_completions"):
            self.assertEqual(run.before[field], count, field)

    def assert_receipt(self, run: LibraryRun, *, kind: str, name: str, scope: str) -> None:
        suffix = ".b3registration" if scope == REGISTRATION else ".b3performance"
        key = name + suffix
        expected_outcome = "saved" if kind == "save_new" else "applied"
        operation = run.before["operation"]
        self.assertIsNotNone(operation)
        self.assertEqual({field: operation[field] for field in
                          ("id", "kind", "phase", "target_key", "target_name", "target_scope", "outcome")},
                         {"id": 1, "kind": kind, "phase": "finished", "target_key": key,
                          "target_name": name, "target_scope": scope, "outcome": expected_outcome})
        self.assertGreater(operation["sequence"], 0)
        self.assertEqual(operation["sequence"], run.before["control_basis"]["submitted_sequence"])
        self.assertGreaterEqual(run.data["replay"]["before_shutdown"]["resolved_sequence"], operation["sequence"])
        self.assertGreaterEqual(run.data["replay"]["before_shutdown"]["last_applied_sequence"], operation["sequence"])
        self.assertEqual(run.before["current"], {
            "key": key, "name": name, "scope": scope,
            "origin": "acknowledged_save" if kind == "save_new" else "recall",
            "modified": False, "missing": False,
        })
        receipts = [state["operation"] for state in run.states if state["operation"] is not None]
        self.assertTrue(receipts)
        self.assertEqual({item["id"] for item in receipts}, {1}, "Repeated input minted another operation")
        self.assertTrue(any(item["outcome"] == "accepted" for item in receipts),
                        "Retain the actual accepted receipt before its completion")
        finished = False
        for item in receipts:
            for field in ("id", "kind", "target_key", "target_name", "target_scope", "sequence"):
                self.assertEqual(item[field], operation[field], f"Receipt retargeted its {field}")
            if finished:
                self.assertEqual(item, operation, "A finished receipt was changed or revived")
            if item["phase"] == "finished":
                self.assertEqual(item, operation)
                finished = True
        self.assertTrue(finished)

    def test_startup_neither_scans_creates_nor_recalls_and_requires_real_post_start_proof(self) -> None:
        for entries in (None, {"Untouched.b3registration": LIBRARY_STATE}):
            with self.subTest(existing_library=entries is not None):
                with self.journey("startup", [], entries=entries) as run:
                    self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
                    self.assert_posts(run, 0)
                    self.assert_storage_counts(run, 0)
                    self.assertEqual(run.library_present, entries is not None)
                    self.assertEqual(run.library_files, entries or {})
                    for state in [*run.states, run.before]:
                        self.assertFalse(state["open"])
                        self.assertEqual(state["catalog"]["generation"], 0)
                        self.assertTrue(state["catalog"]["stale"])
                        self.assertEqual(state["catalog"]["entries"], [])
                        self.assertEqual(state["catalog"]["candidate_count"], 0)
                        self.assertIsNone(state["selected_key"])
                        self.assertIsNone(state["selected_preview"])
                        self.assertIsNone(state["current"])
                        self.assertIsNone(state["operation"])
                        self.assertFalse(state["save_availability"]["available"])
                    paused = [state for state in run.states
                              if state["start_notifications"] == 0 and state["control_posts"] == 1]
                    invalidated = [state for state in run.states
                                   if state["start_notifications"] == 1 and state["control_posts"] == 1]
                    new_posts = [state for state in run.states
                                 if state["start_notifications"] == 1 and state["control_posts"] == 2
                                 and state["control_basis"]["phase"] == "awaiting_acknowledgment"]
                    self.assertTrue(paused, "The real paused restore receipt must be observable")
                    self.assertTrue(invalidated, "Start must invalidate the old receipt before issuing another")
                    self.assertTrue(new_posts, "A new actual post-Start control receipt is required")
                    old_basis = paused[-1]["control_basis"]
                    self.assertEqual(old_basis["phase"], "awaiting_acknowledgment")
                    self.assertGreater(old_basis["submitted_sequence"], 0)
                    self.assertEqual(invalidated[0]["control_basis"], {**old_basis, "phase": "invalid"})
                    proof = run.before["control_basis"]
                    self.assertGreater(proof["desired_revision"], old_basis["desired_revision"])
                    self.assertGreater(proof["submitted_sequence"], old_basis["submitted_sequence"])
                    self.assertEqual(new_posts[-1]["control_basis"], {**proof, "phase": "awaiting_acknowledgment"})
                    self.assertEqual(run.before["restore"]["desired_revision"], proof["desired_revision"])
                    self.assertEqual(run.before["restore"]["submitted_sequence"], proof["submitted_sequence"])
                    self.assertFalse(run.before["restore"]["superseded"])
                    self.assertGreaterEqual(run.data["replay"]["before_shutdown"]["last_applied_sequence"],
                                            proof["submitted_sequence"])

    def test_ctrl_and_command_save_new_writes_canonical_bytes_preserving_legacy_baseline(self) -> None:
        for modifier in ("ctrl", "meta"):
            with self.subTest(shortcut=modifier):
                # Contracted minimum-size interior of Upper preset B.
                events = click(200, 154, 469) + name_and_save_events("Sunday warm", modifier=modifier)
                with self.journey("save-new", events) as run:
                    self.assert_controls(run, EDITED_CONTROLS, dirty=True)
                    self.assert_posts(run, 1)
                    self.assert_storage_counts(run, 1)
                    self.assert_receipt(run, kind="save_new", name="Sunday warm", scope=REGISTRATION)
                    self.assertEqual(run.library_files, {"Sunday warm.b3registration": EDITED_CANONICAL})
                    self.assertTrue(run.library_present)
                    self.assertEqual(run.before["name_draft"], "Sunday warm")
                    self.assertEqual(run.before["selected_preview"]["controls"], EDITED_CONTROLS)
                    self.assertTrue(any(state["name_draft"] == "Sunday warm"
                                        and state["native_text_input_active"] for state in run.states))
                    self.assertTrue(any(state["focus"] == "name" and state["name_draft"] == "Sunday warm"
                                        and state["operation"] is None for state in run.states))
                    self.assertTrue(all(state["legacy_dirty"] for state in run.states
                                        if state["operation"] is not None))
                    saved_path = run.library_path
                if modifier == "ctrl":
                    # A separate process re-reads the actual committed file.
                    with self.journey("cold-preview", tap(300, "R", "ctrl"), library_path=saved_path) as cold:
                        self.assert_controls(cold, INITIAL_CONTROLS, dirty=False)
                        self.assert_posts(cold, 0)
                        self.assert_storage_counts(cold, 0)
                        self.assertIsNone(cold.before["current"])
                        self.assertIsNone(cold.before["operation"])
                        self.assertEqual(cold.before["selected_preview"]["controls"], EDITED_CONTROLS)
                        self.assertEqual(cold.library_files, {"Sunday warm.b3registration": EDITED_CANONICAL})

    def test_existing_name_and_casefolded_same_scope_refuse_without_touching_files(self) -> None:
        entries = {"Existing.b3registration": LIBRARY_STATE}
        for name in ("Existing", "eXiStInG"):
            with self.subTest(name=name):
                with self.journey("collision", name_and_save_events(name), entries=entries) as run:
                    self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
                    self.assert_posts(run, 0)
                    self.assert_storage_counts(run, 0)
                    self.assertEqual(run.library_files, entries)
                    self.assertEqual(run.before["name_draft"], name)
                    self.assertEqual(run.before["focus"], "save_new")
                    self.assertIsNone(run.before["current"])
                    self.assertIsNone(run.before["operation"])
                    for field in ("model_save_availability", "save_availability"):
                        self.assertEqual(run.before[field], {
                            "available": False, "outcome": "invalid_input",
                            "reason": "An entry with this name and scope already exists",
                        })
                    self.assertEqual(run.before["selected_preview"]["controls"], LIBRARY_CONTROLS)

    def test_same_name_in_distinct_scope_is_saved_as_a_separate_performance(self) -> None:
        entries = {"Existing.b3registration": LIBRARY_STATE}
        with self.journey("distinct-scope", name_and_save_events("Existing", performance=True),
                          entries=entries) as run:
            self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
            self.assert_posts(run, 0)
            self.assert_storage_counts(run, 1)
            self.assert_receipt(run, kind="save_new", name="Existing", scope=PERFORMANCE)
            self.assertEqual(run.library_files, {**entries, "Existing.b3performance": INITIAL_CANONICAL})
            self.assertEqual(run.before["save_scope"], PERFORMANCE)
            self.assertEqual(run.before["selected_key"], "Existing.b3performance")
            self.assertEqual(run.before["catalog"]["row_count"], 2)
            self.assertEqual(run.before["selected_preview"]["controls"], INITIAL_CONTROLS)

    def test_row_navigation_enter_space_and_double_click_only_change_preview(self) -> None:
        entries = {"Alpha.b3registration": LIBRARY_STATE, "Zeta.b3performance": FIXED_STATE}
        events = tap(200, "R", "ctrl") + tap(300, "Down") + tap(380, "Return") + tap(440, "Space")
        events += click(510, 100, 148) + click(550, 100, 148)
        events += tap(650, "End") + tap(730, "Home") + tap(810, "PageDown")
        with self.journey("selection", events, entries=entries) as run:
            self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
            self.assert_posts(run, 0)
            self.assert_storage_counts(run, 0)
            self.assertEqual(run.library_files, entries)
            self.assertEqual(run.before["focus"], "list")
            self.assertEqual(run.before["selected_key"], "Zeta.b3performance")
            self.assertEqual(run.before["selected_preview"]["controls"], FIXED_CONTROLS)
            self.assertTrue(run.before["recall_availability"]["available"])
            selected = {state["selected_key"] for state in run.states}
            self.assertTrue({"Alpha.b3registration", "Zeta.b3performance"}.issubset(selected))
            for state in [*run.states, run.before]:
                self.assertIsNone(state["current"])
                self.assertIsNone(state["operation"])

    def test_explicit_registration_recall_restores_every_stored_category_except_expression(self) -> None:
        entries = {"Registration target.b3registration": LIBRARY_STATE}
        events = tap(250, "R", "ctrl") + browser_tabs(350, 4) + tap(600, "Return")
        with self.journey("registration-recall", events, entries=entries) as run:
            self.assert_controls(run, REGISTRATION_CONTROLS, dirty=True)
            self.assert_posts(run, 1)
            self.assert_storage_counts(run, 0)
            self.assert_receipt(run, kind="recall", name="Registration target", scope=REGISTRATION)
            self.assertEqual(run.library_files, entries)
            self.assertEqual(run.before["selected_preview"]["controls"], LIBRARY_CONTROLS)
            self.assertEqual(run.before["selected_preview"]["scope"], REGISTRATION)
            self.assertEqual(run.before["focus"], "recall")

    def test_explicit_performance_recall_includes_saved_expression(self) -> None:
        entries = {"Performance target.b3performance": LIBRARY_STATE}
        events = tap(250, "R", "meta") + browser_tabs(350, 4) + tap(600, "Space")
        with self.journey("performance-recall", events, entries=entries) as run:
            self.assert_controls(run, LIBRARY_CONTROLS, dirty=True)
            self.assert_posts(run, 1)
            self.assert_storage_counts(run, 0)
            self.assert_receipt(run, kind="recall", name="Performance target", scope=PERFORMANCE)
            self.assertEqual(run.library_files, entries)
            self.assertEqual(run.before["selected_preview"]["controls"], LIBRARY_CONTROLS)
            self.assertEqual(run.before["selected_preview"]["scope"], PERFORMANCE)

    def test_reopen_refresh_retain_draft_scope_current_and_independent_selection(self) -> None:
        entries = {"Alpha.b3registration": LIBRARY_STATE, "Zeta.b3performance": FIXED_STATE}
        events = tap(200, "R", "ctrl") + browser_tabs(280, 4) + tap(470, "Return")
        # Recall -> Refresh -> Close -> List -> Name, then retain scope/draft
        # over Escape and reopening. Literal list/Refresh points are from the
        # reviewed 960x700 modal contract, not discovered from app geometry.
        events += browser_tabs(750, 4) + [text_event(930, "Retained draft")]
        events += tap(990, "Tab") + tap(1040, "Right") + tap(1100, "Escape")
        events += tap(1200, "R", "ctrl") + click(1320, 100, 188) + click(1420, 100, 630)
        with self.journey("reopen-refresh", events, entries=entries) as run:
            self.assert_controls(run, REGISTRATION_CONTROLS, dirty=True)
            self.assert_posts(run, 1)
            self.assert_storage_counts(run, 0)
            self.assert_receipt(run, kind="recall", name="Alpha", scope=REGISTRATION)
            self.assertEqual(run.library_files, entries)
            self.assertTrue(run.before["open"])
            self.assertEqual(run.before["name_draft"], "Retained draft")
            self.assertEqual(run.before["save_scope"], PERFORMANCE)
            self.assertEqual(run.before["selected_key"], "Zeta.b3performance")
            self.assertEqual(run.before["selected_preview"]["controls"], FIXED_CONTROLS)
            self.assertEqual(run.before["catalog"]["generation"], 3)
            self.assertFalse(run.before["catalog"]["stale"])
            self.assertTrue(run.before["catalog"]["complete"])
            retained = [state for state in run.states if not state["open"]
                        and state["name_draft"] == "Retained draft"]
            self.assertTrue(retained, "The closed browser must retain its actual draft and current reference")
            for state in retained:
                self.assertEqual(state["save_scope"], PERFORMANCE)
                self.assertEqual(state["current"], run.before["current"])
                self.assertFalse(state["native_text_input_active"])
            self.assertTrue(any(state["open"] and state["focus"] == "save_scope"
                                and state["catalog"]["generation"] == 2
                                and state["name_draft"] == "Retained draft" for state in run.states))

    def test_closing_after_accepted_save_keeps_one_effect_authorization_and_completion(self) -> None:
        events = name_and_save_events("Close save", modifier="meta")
        # Same physical Return is repeated before Up; Escape then hides the
        # accepted operation. Synchronous storage may already have completed;
        # no asynchronous interleaving is assumed or claimed by this journey.
        events = events[:-1] + [(801, "key_down Return none 1"),
                                (802, "key_down Escape none 0"),
                                (803, "key_up Return none"), (804, "key_up Escape none")]
        events += tap(1050, "R", "meta") + tap(1150, "Escape")
        with self.journey("close-save", events) as run:
            self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
            self.assert_posts(run, 0)
            self.assert_storage_counts(run, 1)
            self.assert_receipt(run, kind="save_new", name="Close save", scope=REGISTRATION)
            self.assertEqual(run.library_files, {"Close save.b3registration": INITIAL_CANONICAL})
            self.assertFalse(run.before["open"])
            self.assertEqual(run.before["name_draft"], "Close save")
            self.assertTrue(any(not state["open"] and state["operation"] is not None
                                and state["operation"]["id"] == 1 for state in run.states))
            self.assertFalse(run.before["native_text_input_active"])

    def test_closing_after_accepted_recall_preserves_one_receipt_and_one_control_post(self) -> None:
        entries = {"Close recall.b3registration": LIBRARY_STATE}
        events = tap(250, "R", "ctrl") + browser_tabs(350, 4)
        events += [(600, "key_down Return none 0"), (601, "key_down Return none 1"),
                   (602, "key_down Escape none 0"), (603, "key_up Return none"),
                   (604, "key_up Escape none")]
        events += tap(1000, "R", "ctrl") + tap(1100, "Escape")
        with self.journey("close-recall", events, entries=entries) as run:
            self.assert_controls(run, REGISTRATION_CONTROLS, dirty=True)
            self.assert_posts(run, 1)
            self.assert_storage_counts(run, 0)
            self.assert_receipt(run, kind="recall", name="Close recall", scope=REGISTRATION)
            self.assertEqual(run.library_files, entries)
            self.assertFalse(run.before["open"])
            self.assertTrue(any(state["operation"] is not None
                                and state["operation"]["phase"] == "awaiting_acknowledgment"
                                for state in run.states))
            self.assertTrue(any(not state["open"] and state["operation"] is not None
                                and state["operation"]["id"] == 1 for state in run.states))
            self.assertFalse(run.before["native_text_input_active"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
