#!/usr/bin/env python3
"""Browser input ownership through the actual standalone SDL application.

Requires an already built HAMMOND_STANDALONE_EXECUTABLE. Each bounded process
uses SDL dummy drivers, private files and the established nine-second guard.
Only existing test-side schemas, literal controls and replay builders are
shared. Expected editor transitions and musical command prefixes are explicit;
no production browser, layout, UiModel, Session or serializer is imported.

native_text_input_active reports SDL_IsTextInputActive, not an application flag.
Dummy SDL refuses mouse capture: the pointer cases prove refusal/late-Up and
modal-press suppression, not a captured pointer note surviving browser entry.
"""

from __future__ import annotations

from contextlib import contextmanager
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
    SCHEMA, assert_no_midi_input, assert_presentation, assert_schema,
    reject_nonfinite, unique_object,
)
from test_standalone_midi_replay import UI_REPLAY_SCHEMA, replay_schema
from test_standalone_workflows import (
    INITIAL_CONTROLS, INITIAL_STATE, click, diagnostic_excerpt, replay, tap,
)


PROCESS_TIMEOUT = 9.0
SIZE = (1280, 900)
FIRST_EVENT_MS = 300
EMPTY = ((), (), ())
UPPER_C4 = ((60,), (), ())
LOWER_C4 = ((), (60,), ())
BOTH_C4 = ((60,), (60,), ())
UPPER_C2_C4 = ((36, 60), (), ())
TEXT_FIELDS = (
    "open", "focus", "name_draft", "name_caret", "name_anchor",
    "text_input_active", "native_text_input_active", "window_input_active",
)


def text_event(at_ms: int, value: str) -> tuple[int, str]:
    encoded = value.encode("ascii")
    if not 1 <= len(encoded) <= 31:
        raise ValueError("One literal SDL text event must contain 1--31 bytes")
    return at_ms, "text_hex " + encoded.hex()


def holds(snapshot: dict) -> tuple:
    return (tuple(snapshot["manual_notes"][0]), tuple(snapshot["manual_notes"][1]),
            tuple(snapshot["pedal_ids"]))


def editor(opened: bool, focus: str, draft: str = "", caret: int = 0,
           anchor: int | None = None, *, window_active: bool = True) -> tuple:
    """Literal browser-stage oracle, including the separate window focus gate."""
    wants_text = opened and focus == "name"
    return (opened, focus, draft, caret, caret if anchor is None else anchor,
            wants_text, wants_text and window_active, window_active)


@dataclass(frozen=True)
class BrowserInputRun:
    data: dict
    startup: dict
    startup_elapsed_ms: int
    startup_sequence: int

    @property
    def before(self) -> dict:
        return self.data["library"]["before_shutdown"]


class NativeBrowserInputAcceptance(unittest.TestCase):
    invocations = 0

    @classmethod
    def setUpClass(cls) -> None:
        configured = os.environ.get("HAMMOND_STANDALONE_EXECUTABLE", "")
        if not configured:
            raise RuntimeError("HAMMOND_STANDALONE_EXECUTABLE is required; build the native app first")
        cls.executable = Path(configured).resolve(strict=True)
        if not cls.executable.is_file() or not os.access(cls.executable, os.X_OK):
            raise RuntimeError(f"Required native application is not executable: {cls.executable}")
        cls.binary_hash = hashlib.sha256(cls.executable.read_bytes()).hexdigest()
        print(f"Browser input executable SHA-256: {cls.binary_hash}", flush=True)

    @classmethod
    def tearDownClass(cls) -> None:
        print(f"Actual native browser input subprocesses: {cls.invocations}", flush=True)
        if hashlib.sha256(cls.executable.read_bytes()).hexdigest() != cls.binary_hash:
            raise AssertionError("The native executable changed during browser input acceptance")

    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="hammond-browser-input-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    @contextmanager
    def journey(self, label: str, duration_ms: int, events: list[tuple[int, str]]):
        self.assertEqual(events[0][0], FIRST_EVENT_MS)
        self.assertEqual([at for at, _ in events], sorted(at for at, _ in events),
                         "A fixture must not sort away an out-of-order action")
        self.assertLess(events[-1][0], duration_ms)
        state_path = self.root / "legacy controls.b3controls"
        input_path = self.root / "browser input.b3ui"
        report_path = self.root / "diagnostics.json"
        library_path = self.root / "registration library"
        source = replay(duration_ms, events).encode("ascii")
        state_path.write_bytes(INITIAL_STATE)
        input_path.write_bytes(source)
        environment = os.environ.copy()
        environment.update(SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy")
        started = time.monotonic()
        self.__class__.invocations += 1
        try:
            process = subprocess.run(
                [str(self.executable), "--state", str(state_path),
                 "--library", str(library_path), "--input-script", str(input_path),
                 "--diagnostics", str(report_path),
                 "--width", str(SIZE[0]), "--height", str(SIZE[1])],
                cwd=self.root, env=environment, stdin=subprocess.DEVNULL,
                capture_output=True, encoding="utf-8", errors="strict",
                timeout=PROCESS_TIMEOUT, check=False,
            )
        except subprocess.TimeoutExpired as error:
            self.fail(f"{label} exceeded the unchanged {PROCESS_TIMEOUT}s child guard: {error}\n"
                      + diagnostic_excerpt(report_path))
        elapsed = time.monotonic() - started
        self.assertEqual(process.returncode, 0,
                         f"{label}: exit={process.returncode}; observed wall={elapsed:.3f}s\n"
                         f"stdout: {process.stdout}\nstderr: {process.stderr}\n"
                         + (diagnostic_excerpt(report_path) if process.returncode else ""))
        self.assertEqual(process.stderr, "", f"{label}: unexpected application error")
        self.assertTrue(report_path.is_file())
        data = json.loads(report_path.read_text(encoding="utf-8"),
                          object_pairs_hook=unique_object, parse_constant=reject_nonfinite)
        try:
            self.assert_common(data, duration_ms, len(events), state_path, library_path)
            self.assertEqual(input_path.read_bytes(), source)
            self.assertEqual(state_path.read_bytes(), INITIAL_STATE,
                             "Modal input must preserve the exact noncanonical legacy file")
            self.assertFalse(library_path.exists(), "Typing/browsing must not create library storage")
            self.assertEqual({path.name for path in self.root.iterdir()},
                             {state_path.name, input_path.name, report_path.name})
            # SDL can deliver real initial inactive/focus events. With no
            # submission failures, the synchronous reported-post count is the
            # exact Session sequence: successful posts start at one. This
            # pre-action baseline does not depend on a sampled acknowledgment
            # or subtraction of the expected final command count.
            library_startup = [item for item in data["library"]["observations"]
                               if item["elapsed_ms"] < FIRST_EVENT_MS]
            self.assertTrue(library_startup, "A closed startup copy must precede the first action")
            for item in library_startup:
                state = item["state"]
                self.assertFalse(state["open"])
                self.assertEqual(state["focus"], "list")
                self.assertFalse(state["text_input_active"])
                self.assertFalse(state["native_text_input_active"],
                                 "SDL text input must already be stopped at closed startup")
            startup = library_startup[-1]
            baseline = startup["state"]
            self.assertTrue(baseline["window_input_active"])
            self.assertTrue(baseline["commands_enabled"])
            self.assertEqual(baseline["desired_controls"], INITIAL_CONTROLS)
            self.assertEqual(baseline["submission_failures"], 0)
            for field, expected in (("prepare_notifications", 1), ("start_notifications", 1),
                                    ("stop_notifications", 0)):
                self.assertEqual(baseline[field], expected, field)
            basis = baseline["control_basis"]
            self.assertIn(basis["phase"], {"awaiting_acknowledgment", "proved"})
            identity = (basis["desired_revision"], basis["submitted_sequence"])
            for value in identity:
                self.assertGreater(value, 0)
            restore = baseline["restore"]
            self.assertEqual(restore["origin"], "startup")
            self.assertFalse(restore["superseded"])
            self.assertEqual((restore["desired_revision"], restore["submitted_sequence"]), identity)
            origin = baseline["submission_results"]
            self.assertGreater(origin, 0)
            self.assertLess(origin, (1 << 64) - 1, "A saturated count cannot establish a sequence")
            self.assertGreaterEqual(origin, identity[1])

            # The exact post-Start identity must actually become Proved in a
            # fresh copied observation. Main may first sample it after 300 ms.
            proved = [item["state"] for item in data["library"]["observations"][len(library_startup) - 1:]
                      if item["state"]["observation_fresh"]
                      and item["state"]["control_basis"]["phase"] == "proved"]
            self.assertTrue(proved, "Require fresh proof of the original post-Start control identity")
            for state in (proved[0], data["library"]["before_shutdown"]):
                proof = state["control_basis"]
                self.assertEqual(proof["phase"], "proved")
                self.assertEqual((proof["desired_revision"], proof["submitted_sequence"]), identity)
                self.assertEqual(state["desired_controls"], INITIAL_CONTROLS)
                self.assertEqual(state["actual_controls"], INITIAL_CONTROLS)
                self.assertFalse(state["controls_pending"])
                self.assertEqual(state["restore"]["origin"], "startup")
                self.assertEqual((state["restore"]["desired_revision"],
                                  state["restore"]["submitted_sequence"]), identity)
                self.assertFalse(state["restore"]["pending"])
                self.assertFalse(state["restore"]["superseded"])
                self.assertIsNone(state["restore"]["controls"])
                for field in ("control_intents", "control_posts"):
                    self.assertEqual(state[field], baseline[field], field)

            # Acknowledgment through origin remains mandatory even if newer
            # scripted commands are already queued when this copy is recorded.
            acknowledged = [item for item in data["replay"]["observations"]
                            if item["last_applied_sequence"] == item["resolved_sequence"] == origin
                            and item["controls"] == INITIAL_CONTROLS and holds(item) == EMPTY]
            self.assertTrue(acknowledged, "Require an acknowledged INITIAL/EMPTY startup prefix")
            yield BrowserInputRun(data, startup["state"], startup["elapsed_ms"], origin)
        except (AssertionError, KeyError, TypeError, ValueError) as error:
            raise AssertionError(f"{label}: {type(error).__name__}: {error}\n"
                                 + diagnostic_excerpt(data)) from error

    def assert_common(self, data: dict, duration: int, event_count: int,
                      state_path: Path, library_path: Path) -> None:
        assert_schema(self, data, {
            **SCHEMA, "replay": replay_schema(data["replay"], UI_REPLAY_SCHEMA),
        })
        assert_no_midi_input(self, data)
        assert_presentation(self, data)
        self.assertEqual(data["schema_version"], 3)
        self.assertEqual(data["application"], "hammond_standalone")
        self.assertEqual(data["state_path"], str(state_path))
        self.assertEqual(data["errors"], {"count": 0, "last": ""})
        runtime, audio, session = data["runtime"], data["audio"], data["session"]
        self.assertEqual((runtime["video_driver"], runtime["renderer"]), ("dummy", "software"))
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
        for field in ("recovery_count", "queue_overflows", "rejected_commands", "fault_flags"):
            self.assertEqual(session[field], 0, field)
        # Only the existing redundant shutdown ReleaseUiNotes may be discarded.
        self.assertGreaterEqual(session["discarded_commands"], 0)
        self.assertLessEqual(session["discarded_commands"], 1)
        self.assertFalse(data["smoke"]["requested"])

        observed = data["replay"]
        for field in ("completed", "delivered", "passed", "final_acknowledged",
                      "snapshot_available_before_shutdown", "session_running_before_shutdown"):
            self.assertTrue(observed[field], field)
        self.assertEqual(observed["duration_ms"], duration)
        self.assertEqual(observed["scheduled_events"], event_count)
        self.assertEqual(observed["pushed_events"], event_count)
        self.assertEqual(observed["device_starts"], 1)
        self.assertEqual(observed["observation_capacity"], 512)
        self.assertEqual(observed["ui_observation_capacity"], 512)
        self.assertFalse(observed["observations_truncated"])
        self.assertFalse(observed["ui_observations_truncated"])
        self.assertFalse(observed["controls_pending_before_shutdown"])
        self.assertFalse(observed["save_pending_before_shutdown"])
        self.assertTrue(observed["observations"])
        self.assertEqual(observed["desired_controls_before_shutdown"], INITIAL_CONTROLS)
        self.assertEqual(observed["before_shutdown"]["controls"], INITIAL_CONTROLS)
        self.assertEqual(data["controls"], INITIAL_CONTROLS)

        library = data["library"]
        self.assertEqual(library["model"], "standalone-library-model-v1")
        self.assertEqual(Path(library["root"]), library_path.resolve())
        self.assertTrue(library["root_resolved"])
        self.assertEqual(library["root_reason"], "")
        self.assertEqual(library["observation_capacity"], 512)
        self.assertFalse(library["observations_truncated"])
        self.assertTrue(library["observations"])
        previous_elapsed = 0
        for item in library["observations"]:
            self.assertGreaterEqual(item["elapsed_ms"], previous_elapsed)
            previous_elapsed = item["elapsed_ms"]
            state = item["state"]
            wants_text = state["open"] and state["focus"] == "name"
            self.assertEqual(state["text_input_active"], wants_text)
            self.assertEqual(state["native_text_input_active"],
                             wants_text and state["window_input_active"],
                             "Actual SDL text activity must follow both Name and native window focus")
            self.assertLessEqual(state["name_caret"], len(state["name_draft"]))
            self.assertLessEqual(state["name_anchor"], len(state["name_draft"]))
            self.assertFalse(state["scrollbar_dragging"])
            self.assertFalse(state["mutations_exhausted"])
            self.assertEqual(state["submission_failures"], 0)
            self.assertIsNone(state["operation"])
            self.assertIsNone(state["current"])
            for field in ("save_effects", "save_authorizations", "save_completions"):
                self.assertEqual(state[field], 0, field)
        before = library["before_shutdown"]
        self.assertIsNotNone(before, "Require a copied pre-cleanup browser state")
        self.assertEqual(before["desired_controls"], INITIAL_CONTROLS)
        self.assertEqual(before["actual_controls"], INITIAL_CONTROLS)
        self.assertFalse(before["legacy_dirty"])
        self.assertFalse(before["controls_pending"])
        self.assertFalse(before["restore"]["pending"])
        self.assertEqual(before["control_basis"]["phase"], "proved")
        frames = [*data["presentation"]["observations"], data["presentation"]["before_shutdown"]]
        for frame in frames:
            self.assertEqual((frame["workspace"], frame["presentation"]), ("play", "dimensional"))

    def assert_editor_path(self, run: BrowserInputRun, expected: list[tuple[int, tuple]]) -> None:
        observations = [(run.startup_elapsed_ms, run.startup)]
        observations += [(item["elapsed_ms"], item["state"])
                         for item in run.data["library"]["observations"]
                         if item["elapsed_ms"] >= FIRST_EVENT_MS]
        path = []
        for elapsed, state in observations:
            value = tuple(state[field] for field in TEXT_FIELDS)
            if not path or path[-1][1] != value:
                path.append((elapsed, value))
        self.assertEqual([value for _, value in path], [value for _, value in expected],
                         "Every observed editor/native-text transition must match its literal stage")
        for (elapsed, _), (earliest, _) in zip(path, expected):
            self.assertGreaterEqual(elapsed, earliest)
        self.assertEqual(tuple(run.before[field] for field in TEXT_FIELDS), expected[-1][1])

    def assert_note_prefixes(self, run: BrowserInputRun, commands: list[tuple[int, tuple]], *,
                             on: int, off: int, required: set[int] | None = None) -> None:
        """Every copied sequence maps to one exact action prefix, including releases."""
        observed = run.data["replay"]
        origin = run.startup_sequence
        final = origin + len(commands)
        states = [EMPTY, *(state for _, state in commands)]
        earliest = [0, *(at for at, _ in commands)]
        previous_applied = previous_submitted = previous_elapsed = 0
        seen = set()
        for item in observed["observations"]:
            applied, submitted = item["last_applied_sequence"], item["last_submitted_sequence"]
            self.assertEqual(item["resolved_sequence"], applied)
            self.assertGreaterEqual(applied, previous_applied)
            self.assertGreaterEqual(submitted, previous_submitted)
            self.assertGreaterEqual(item["elapsed_ms"], previous_elapsed)
            self.assertLessEqual(applied, submitted)
            self.assertLessEqual(submitted, final)
            self.assertEqual(item["controls"], INITIAL_CONTROLS)
            if applied < origin:
                self.assertEqual(holds(item), EMPTY, "Native startup has no playing owner")
            else:
                prefix = applied - origin
                self.assertIn(prefix, range(len(states)))
                self.assertEqual(holds(item), states[prefix], f"Wrong original owner at prefix {prefix}")
                self.assertGreaterEqual(item["elapsed_ms"], earliest[prefix])
                seen.add(prefix)
            previous_applied, previous_submitted = applied, submitted
            previous_elapsed = item["elapsed_ms"]
        required = set(range(len(states))) if required is None else required
        self.assertTrue(required.issubset(seen), f"Missing acknowledged command prefixes: {required - seen}")
        self.assertEqual(observed["accepted_note_on_commands"], on)
        self.assertEqual(observed["accepted_note_off_commands"], off)
        self.assertEqual(observed["last_submitted_sequence"], final,
                         "Modal input must not inject an extra release, panic, or control command")
        before = observed["before_shutdown"]
        self.assertEqual((before["last_applied_sequence"], before["resolved_sequence"]), (final, final))
        self.assertEqual(holds(before), states[-1], "Shutdown cannot stand in for a real scripted Up")
        self.assertEqual(run.before["submission_results"] - run.startup["submission_results"], len(commands))
        for field in ("control_intents", "control_posts"):
            self.assertEqual(run.before[field], run.startup[field], field)

    def assert_overlay_prefix(self, run: BrowserInputRun, overlay: str, prefix: int, expected: tuple) -> None:
        self.assertTrue(any(item["overlay"] == overlay
                            and item["last_applied_sequence"] == run.startup_sequence + prefix
                            and holds(item) == expected
                            for item in run.data["replay"]["observations"]),
                        f"Require acknowledged owners {expected} in {overlay} at prefix {prefix}")

    def assert_capture_refusals(self, run: BrowserInputRun, attempts: int) -> None:
        self.assertEqual(run.data["presentation"]["before_shutdown"]["pointer_capture"], {
            "sdl_captured": False, "ui_captured": False, "attempts": attempts,
            "successes": 0, "losses": 0, "release_calls": 0,
        })

    def test_actual_text_starts_only_in_name_and_stops_on_leave_and_close(self) -> None:
        events = tap(300, "R", "ctrl") + [text_event(400, "Ignored")]
        events += tap(500, "Tab") + [text_event(600, "Sunday"), text_event(700, " warm")]
        events += tap(800, "Home") + tap(900, "Right", "shift") + [text_event(1000, "M")]
        events += tap(1100, "End") + tap(1200, "Backspace") + tap(1300, "Tab")
        events += [text_event(1400, "Ignored")] + tap(1500, "Tab", "shift")
        # Literal Close center in the frozen 1280x900 modal, not discovered geometry.
        events += click(1650, 1092, 162) + [text_event(1750, "Ignored")]
        events += tap(1850, "R", "ctrl") + tap(1950, "Tab")
        with self.journey("text-lifetime", 2250, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (300, editor(True, "list")),
                (500, editor(True, "name")), (600, editor(True, "name", "Sunday", 6)),
                (700, editor(True, "name", "Sunday warm", 11)),
                (800, editor(True, "name", "Sunday warm", 0)),
                (900, editor(True, "name", "Sunday warm", 1, 0)),
                (1000, editor(True, "name", "Munday warm", 1)),
                (1100, editor(True, "name", "Munday warm", 11)),
                (1200, editor(True, "name", "Munday war", 10)),
                (1300, editor(True, "save_scope", "Munday war", 10)),
                (1500, editor(True, "name", "Munday war", 10)),
                (1650, editor(False, "close", "Munday war", 10)),
                (1850, editor(True, "close", "Munday war", 10)),
                (1950, editor(True, "list", "Munday war", 10)),
            ])
            self.assert_note_prefixes(run, [], on=0, off=0)
            self.assert_capture_refusals(run, 0)

    def test_focus_loss_stops_native_text_and_gain_resumes_only_the_name_field(self) -> None:
        events = tap(300, "R", "ctrl") + tap(450, "Tab") + [text_event(550, "Warm")]
        events += [(700, "focus_lost"), text_event(800, "DROP"), (950, "focus_gained"),
                   text_event(1050, " tone")]
        events += tap(1200, "Tab") + [(1350, "focus_lost"), text_event(1450, "DROP"),
                                      (1600, "focus_gained"), text_event(1700, "DROP")]
        events += tap(1850, "Tab", "shift") + [text_event(1950, "s")] + tap(2100, "Escape")
        with self.journey("window-focus-text", 2400, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (300, editor(True, "list")),
                (450, editor(True, "name")), (550, editor(True, "name", "Warm", 4)),
                (700, editor(True, "name", "Warm", 4, window_active=False)),
                (950, editor(True, "name", "Warm", 4)),
                (1050, editor(True, "name", "Warm tone", 9)),
                (1200, editor(True, "save_scope", "Warm tone", 9)),
                (1350, editor(True, "save_scope", "Warm tone", 9, window_active=False)),
                (1600, editor(True, "save_scope", "Warm tone", 9)),
                (1850, editor(True, "name", "Warm tone", 9)),
                (1950, editor(True, "name", "Warm tones", 10)),
                (2100, editor(False, "name", "Warm tones", 10)),
            ])
            # Genuine focus loss retains its existing scoped-release policy.
            # Browser Escape contributes no third release.
            self.assert_note_prefixes(run, [(700, EMPTY), (1350, EMPTY)], on=0, off=0)

    def test_original_keyboard_and_space_releases_survive_name_and_escape(self) -> None:
        # Two reverse tabs focus Lower C4 without creating a pointer owner.
        events = tap(300, "Tab", "shift") + tap(350, "Tab", "shift")
        events += [(500, "key_down A none 0"), (800, "key_down Space none 0")]
        events += tap(1200, "R", "ctrl") + tap(1320, "Tab") + [text_event(1420, "AWSD")]
        events += [(1650, "key_up A alt+meta")] + tap(1950, "Escape")
        events += [(2100, "key_down Space none 1"), (2300, "key_up Space ctrl+meta"),
                   (2650, "key_down Space none 0"), (2950, "key_up Space alt+shift")]
        with self.journey("original-keyboard-space", 3250, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (1200, editor(True, "list")),
                (1320, editor(True, "name")), (1420, editor(True, "name", "AWSD", 4)),
                (1950, editor(False, "name", "AWSD", 4)),
            ])
            self.assert_note_prefixes(run, [
                (500, UPPER_C4), (800, BOTH_C4), (1650, LOWER_C4),
                (2300, EMPTY), (2650, LOWER_C4), (2950, EMPTY),
            ], on=3, off=3)
            self.assert_overlay_prefix(run, "registration", 2, BOTH_C4)
            self.assert_overlay_prefix(run, "registration", 3, LOWER_C4)
            self.assert_overlay_prefix(run, "none", 3, LOWER_C4)

    def test_modal_key_and_held_open_shortcut_need_real_up_before_reactivation(self) -> None:
        events = [(300, "key_down R ctrl 0")] + tap(450, "Tab")
        events += [(550, "key_down A none 0"), text_event(650, "Quiet")]
        events += tap(850, "Escape")
        events += [(1000, "key_down R ctrl 1"), (1100, "key_down A none 1"),
                   (1200, "key_down R meta 0"), (1300, "key_down A none 0"),
                   (1450, "key_up A alt+shift"), (1600, "key_down A none 0"),
                   (1800, "key_up A none"), (1900, "key_up R ctrl")]
        events += tap(2050, "R", "meta") + tap(2200, "Escape")
        with self.journey("held-physical-keys", 2450, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (300, editor(True, "list")),
                (450, editor(True, "name")), (650, editor(True, "name", "Quiet", 5)),
                (850, editor(False, "name", "Quiet", 5)),
                (2050, editor(True, "name", "Quiet", 5)),
                (2200, editor(False, "name", "Quiet", 5)),
            ])
            # The endpoint below proves the held owner even when main-thread
            # copies skip the short-lived prefix of the 1600 Down / 1800 Up.
            # Every prefix actually copied in this full journey stays exact.
            self.assert_note_prefixes(run, [(1600, UPPER_C4), (1800, EMPTY)],
                                      on=1, off=1, required={0, 2})

        # Replay completion requires a fresh acknowledged final state before
        # shutdown cleanup. End this additional process before the real Up so
        # that state must contain the Upper C4 owner at prefix 1.
        held_events = [event for event in events if event[0] < 1800]
        with self.journey("held-physical-keys-endpoint", 1750, held_events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (300, editor(True, "list")),
                (450, editor(True, "name")), (650, editor(True, "name", "Quiet", 5)),
                (850, editor(False, "name", "Quiet", 5)),
            ])
            self.assert_note_prefixes(run, [(1600, UPPER_C4)], on=1, off=0)

    def test_outside_panel_clicks_cannot_activate_underlying_controls_or_notes(self) -> None:
        events = [(300, "key_down A none 0")] + tap(650, "R", "ctrl")
        # All literal points lie outside B=(120,130,1040,640). They cover
        # Rotary, drawbar, preset, pedal, legacy Save/Load, Panic, Audio, Flat.
        for at, x, y in ((800, 130, 66), (900, 60, 350), (1000, 35, 590),
                         (1100, 60, 815), (1200, 1072, 40), (1300, 1150, 40),
                         (1400, 1228, 74), (1500, 1072, 74), (1600, 994, 80)):
            events += click(at, x, y)
        events += tap(1800, "Escape") + [(2050, "key_up A alt+meta")]
        with self.journey("outside-panel", 2350, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (650, editor(True, "list")),
                (1800, editor(False, "list")),
            ])
            self.assert_note_prefixes(run, [(300, UPPER_C4), (2050, EMPTY)], on=1, off=1)
            self.assert_overlay_prefix(run, "registration", 1, UPPER_C4)
            self.assert_overlay_prefix(run, "none", 1, UPPER_C4)
            self.assert_capture_refusals(run, 0)

    def test_capture_refusal_and_late_pointer_up_do_not_release_keyboard_owner(self) -> None:
        events = [(300, "key_down A none 0"), (550, "mouse_down 222 580")]
        events += tap(850, "R", "ctrl") + [(1050, "mouse_move 625 580")]
        events += tap(1250, "Escape") + [(1450, "mouse_move 625 580"),
                                         (1650, "mouse_up -80 -80"),
                                         (1900, "key_up A ctrl+shift")]
        with self.journey("pointer-capture-refusal", 2200, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (850, editor(True, "list")),
                (1250, editor(False, "list")),
            ])
            # Dummy SDL emits On then immediate CaptureLost/Off. Prefix 2 may
            # occur within one callback; if copied, its exact C2 owner is checked.
            self.assert_note_prefixes(run, [
                (300, UPPER_C4), (550, UPPER_C2_C4), (550, UPPER_C4), (1900, EMPTY),
            ], on=2, off=2, required={0, 1, 3, 4})
            self.assert_overlay_prefix(run, "registration", 3, UPPER_C4)
            self.assert_overlay_prefix(run, "none", 3, UPPER_C4)
            self.assert_capture_refusals(run, 1)

    def test_browser_pointer_press_stays_suppressed_through_close_until_real_up(self) -> None:
        events = [(300, "key_down A none 0")] + tap(650, "R", "ctrl")
        events += [(800, "mouse_down 200 680"), text_event(950, "Pointer")]
        events += tap(1150, "Escape") + [(1350, "mouse_move 222 580"),
                                         (1550, "mouse_up 222 580"),
                                         (1750, "mouse_down 222 580"),
                                         (1850, "mouse_up -80 -80"),
                                         (2050, "key_up A alt+meta")]
        with self.journey("modal-pointer-through-close", 2350, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (650, editor(True, "list")),
                (800, editor(True, "name")), (950, editor(True, "name", "Pointer", 7)),
                (1150, editor(False, "name", "Pointer", 7)),
            ])
            # Motion after Close remains inert. Only the new real Down after
            # the browser press's real Up reaches Upper C2; capture then fails.
            self.assert_note_prefixes(run, [
                (300, UPPER_C4), (1750, UPPER_C2_C4), (1750, UPPER_C4), (2050, EMPTY),
            ], on=2, off=2, required={0, 1, 3, 4})
            self.assert_overlay_prefix(run, "registration", 1, UPPER_C4)
            self.assert_overlay_prefix(run, "none", 1, UPPER_C4)
            self.assert_capture_refusals(run, 1)

    def test_duplicate_browser_pointer_downs_cannot_attempt_capture_before_real_up(self) -> None:
        # Retain the original 12-action diagnostic, translated by 200 ms to
        # preserve this fixture's acknowledged pre-action startup boundary.
        events = [(300, "key_down A none 0")] + tap(500, "R", "ctrl")
        events += [(650, "mouse_down 200 680")] + tap(800, "Escape")
        events += [(1000, "mouse_down 222 580"), (1200, "mouse_down 222 580"),
                   (1400, "mouse_up 222 580"), (1600, "mouse_down 222 580"),
                   (1700, "mouse_up 222 580"), (1900, "key_up A none")]
        with self.journey("modal-duplicate-pointer-downs", 2200, events) as run:
            self.assert_editor_path(run, [
                (0, editor(False, "list")), (500, editor(True, "list")),
                (650, editor(True, "name")), (800, editor(False, "name")),
            ])
            # Neither duplicate may attempt native capture or synthesize loss
            # that clears the browser press's physical-down suppression. Only
            # the fresh Down after its real Up may create Upper C2; dummy SDL
            # immediately refuses that capture and releases only the pointer.
            self.assert_note_prefixes(run, [
                (300, UPPER_C4), (1600, UPPER_C2_C4), (1600, UPPER_C4), (1900, EMPTY),
            ], on=2, off=2, required={0, 1, 3, 4})
            self.assert_overlay_prefix(run, "registration", 1, UPPER_C4)
            self.assert_overlay_prefix(run, "none", 1, UPPER_C4)
            self.assert_capture_refusals(run, 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
