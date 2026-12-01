#!/usr/bin/env python3
"""Stopped-load and audio-restart library journeys through the real SDL app.

Three private subprocesses use explicit dummy SDL drivers and the unchanged
nine-second child guard. The unavailable-audio endpoint deliberately reaches
the application's existing two-second acknowledgment drain failure. Recovery
still exits one because its original error remains in the replay result. Exact
stderr and JSON distinguish those expected results from sanitizer/process
failures; ASan/UBSan/LSan settings are inherited without modification.

No production model, serializer, UI geometry or callback stand-in is imported.
Only strict diagnostic schemas, replay-text builders and literal control/file
fixtures are shared. This is software routing coverage, not hardware testing.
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
from test_standalone_library_app import (
    INITIAL_CANONICAL, LIBRARY_CONTROLS, LIBRARY_STATE, REGISTRATION,
    REGISTRATION_CONTROLS, browser_tabs, name_and_save_events, text_event,
)
from test_standalone_midi_replay import UI_REPLAY_SCHEMA, replay_schema
from test_standalone_workflows import (
    INITIAL_CONTROLS, INITIAL_STATE, diagnostic_excerpt, replay, tap,
)


PROCESS_TIMEOUT = 9.0
SIZE = (960, 700)
INVALID_DEVICE = "Hammond A034 nonexistent dummy output"
OPEN_ERROR = "No Audio: Cannot open audio output: No such device"
DRAIN_ERROR = (
    "Input replay could not finish delivery and acknowledgment within its bounded drain interval"
)
REPLAY_ERROR = "Native input replay failed or was interrupted; inspect the copied diagnostics"
TARGET_KEY = "Alpha.b3registration"

# Literal unprepared Session defaults, distinct from both the proposed audition
# and the staged legacy file. A stopped Load must not claim these are its sound.
UNPREPARED_CONTROLS = {
    "manual_drawbars": [[[0] * 9, [0] * 9], [[0] * 9, [0] * 9]],
    "selected_banks": [1, 1], "fixed_registrations": [0, 0],
    "preset_selections": [11, 11], "route_enabled": [True, True],
    "expression": 1, "pedal_drawbars": [0, 0],
    "percussion": {"enabled": False, "harmonic": 0, "volume": 0, "decay": 0},
}


def stopped_load_events() -> list[tuple[int, str]]:
    """Actual legacy Load, then attempts at both disabled named actions."""
    events = tap(200, "O", "ctrl") + tap(300, "R", "ctrl")
    events += tap(400, "Tab") + [text_event(450, "Recovered")]
    events += tap(500, "Tab") + tap(550, "Tab") + tap(600, "Return")
    events += tap(650, "Tab") + tap(700, "Return")
    return events


def apply_default_events(at_ms: int) -> list[tuple[int, str]]:
    # Audio focus is Previous, Next, Rate, Buffer, Apply, Close. Home on the
    # first stop explicitly chooses Default output, including after bad open.
    return (tap(at_ms, "Comma", "ctrl") + tap(at_ms + 60, "Home")
            + browser_tabs(at_ms + 110, 4) + tap(at_ms + 300, "Return"))


@dataclass(frozen=True)
class StoppedRun:
    data: dict
    files: dict[str, bytes]

    @property
    def before(self) -> dict:
        return self.data["library"]["before_shutdown"]

    @property
    def states(self) -> list[dict]:
        return [item["state"] for item in self.data["library"]["observations"]]


class NativeLibraryStoppedAcceptance(unittest.TestCase):
    invocations = 0

    @classmethod
    def setUpClass(cls) -> None:
        configured = os.environ.get("HAMMOND_STANDALONE_EXECUTABLE", "")
        if not configured:
            raise RuntimeError("HAMMOND_STANDALONE_EXECUTABLE is required; build the native app first")
        cls.executable = Path(configured).resolve(strict=True)
        if not cls.executable.is_file() or not os.access(cls.executable, os.X_OK):
            raise RuntimeError(f"Required native application is not executable: {cls.executable}")
        print("Stopped-library executable SHA-256: "
              + hashlib.sha256(cls.executable.read_bytes()).hexdigest(), flush=True)

    @classmethod
    def tearDownClass(cls) -> None:
        print(f"Actual stopped-library subprocesses: {cls.invocations}", flush=True)

    @contextmanager
    def journey(self, label: str, duration: int, events: list[tuple[int, str]], *,
                bad_device: bool, recovered: bool, starts: int,
                entries: dict[str, bytes]):
        with tempfile.TemporaryDirectory(prefix="hammond-library-stopped-") as temporary:
            directory = Path(temporary)
            state = directory / "legacy controls.b3controls"
            source = directory / "stopped input.b3ui"
            diagnostics = directory / "diagnostics.json"
            library = directory / "registration library"
            library.mkdir()
            state.write_bytes(INITIAL_STATE)
            input_bytes = replay(duration, events).encode("ascii")
            source.write_bytes(input_bytes)
            for name, payload in entries.items():
                (library / name).write_bytes(payload)
            environment = os.environ.copy()
            environment.update(SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy")
            # SDL otherwise permits this environment variable to replace a
            # null/default device name. Instrumentation variables stay intact.
            environment.pop("SDL_AUDIO_DEVICE_NAME", None)
            command = [str(self.executable), "--state", str(state), "--library", str(library),
                       "--input-script", str(source), "--diagnostics", str(diagnostics),
                       "--width", str(SIZE[0]), "--height", str(SIZE[1])]
            if bad_device:
                command += ["--device", INVALID_DEVICE]
            self.__class__.invocations += 1
            started = time.monotonic()
            try:
                process = subprocess.run(command, cwd=directory, env=environment,
                                         stdin=subprocess.DEVNULL, capture_output=True,
                                         encoding="utf-8", errors="strict", check=False,
                                         timeout=PROCESS_TIMEOUT)
            except subprocess.TimeoutExpired as error:
                self.fail(f"{label} exceeded the unchanged {PROCESS_TIMEOUT}s child guard: {error}\n"
                          + diagnostic_excerpt(diagnostics))
            elapsed = time.monotonic() - started
            detail = (f"{label}: exit={process.returncode}; wall={elapsed:.3f}s\n"
                      f"stdout: {process.stdout}\nstderr: {process.stderr}\n")
            self.assertTrue(diagnostics.is_file(), detail + "Requested diagnostics are missing")
            data = json.loads(diagnostics.read_text(encoding="utf-8"),
                              object_pairs_hook=unique_object, parse_constant=reject_nonfinite)
            try:
                # Expected exit one cannot absorb instrumentation diagnostics.
                combined = process.stdout + process.stderr
                self.assertNotRegex(combined,
                                    r"AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer|runtime error:")
                expected_errors = []
                if bad_device:
                    expected_errors.append(OPEN_ERROR)
                    if not recovered:
                        expected_errors.append(DRAIN_ERROR)
                    expected_errors.append(REPLAY_ERROR)
                self.assertEqual(process.returncode, int(bad_device), detail)
                self.assertEqual(process.stdout, "", detail)
                self.assertEqual(process.stderr,
                                 "".join(f"hammond_standalone: {error}\n" for error in expected_errors), detail)
                self.assert_common(data, state, library, duration, len(events), starts,
                                   running=recovered, expected_errors=expected_errors)
                self.assertEqual(state.read_bytes(), INITIAL_STATE, "Named work changed the legacy file")
                self.assertEqual(source.read_bytes(), input_bytes, "The app changed its replay input")
                self.assertEqual({path.name for path in directory.iterdir()},
                                 {state.name, source.name, diagnostics.name, library.name})
                files = {}
                for path in library.iterdir():
                    self.assertTrue(path.is_file(), f"Unexpected storage residue: {path.name}")
                    self.assertFalse(path.is_symlink(), f"Unexpected library symlink: {path.name}")
                    files[path.name] = path.read_bytes()
                for name, payload in entries.items():
                    self.assertEqual(files.get(name), payload, "An existing registration was changed")
                yield StoppedRun(data, files)
            except (AssertionError, KeyError, TypeError, ValueError) as error:
                raise AssertionError(detail + f"{type(error).__name__}: {error}\n"
                                     + diagnostic_excerpt(data)) from error

    def assert_common(self, data: dict, state: Path, library: Path, duration: int,
                      event_count: int, starts: int, *, running: bool,
                      expected_errors: list[str]) -> None:
        schema = dict(SCHEMA)
        schema["replay"] = replay_schema(data["replay"], UI_REPLAY_SCHEMA)
        assert_schema(self, data, schema)
        assert_no_midi_input(self, data)
        assert_presentation(self, data)
        self.assertEqual(data["schema_version"], 3)
        self.assertEqual(data["application"], "hammond_standalone")
        self.assertEqual(data["state_path"], str(state))
        self.assertEqual(data["errors"], {"count": len(expected_errors),
                                          "last": expected_errors[-1] if expected_errors else ""})
        runtime, audio, session = data["runtime"], data["audio"], data["session"]
        self.assertEqual(runtime["video_driver"], "dummy")
        self.assertEqual(runtime["renderer"], "software")
        self.assertEqual((runtime["window_width"], runtime["window_height"]), SIZE)
        self.assertEqual((runtime["drawable_width"], runtime["drawable_height"]), SIZE)
        self.assertGreater(runtime["rendered_images"], 0)
        self.assertFalse(runtime["screenshot_written"])
        self.assertFalse(runtime["screenshot_while_held"])
        self.assertEqual(audio["driver"], "dummy")
        self.assertEqual(audio["open_before_shutdown"], running)
        self.assertEqual(audio["running_before_shutdown"], running)
        for field in ("render_failures", "format_failures", "overrange_failures", "overrange_samples",
                      "nonfinite_failures", "nonfinite_samples"):
            self.assertEqual(audio[field], 0, field)
        self.assertTrue(session["snapshot_available"])
        self.assertEqual(session["prepared"], running)
        self.assertFalse(session["running_after_shutdown"])
        self.assertFalse(session["held_after_shutdown"])
        for field in ("recovery_count", "queue_overflows", "rejected_commands", "fault_flags"):
            self.assertEqual(session[field], 0, field)
        self.assertFalse(data["smoke"]["requested"])
        self.assertFalse(data["smoke"]["note_on_sent"])
        self.assertFalse(data["smoke"]["note_off_sent"])

        replayed = data["replay"]
        self.assertEqual(replayed["duration_ms"], duration)
        self.assertEqual(replayed["scheduled_events"], event_count)
        self.assertEqual(replayed["pushed_events"], event_count)
        self.assertTrue(replayed["delivered"])
        self.assertEqual(replayed["completed"], running)
        self.assertEqual(replayed["final_acknowledged"], running)
        self.assertEqual(replayed["passed"], running and not expected_errors)
        self.assertTrue(replayed["snapshot_available_before_shutdown"])
        self.assertEqual(replayed["session_running_before_shutdown"], running)
        self.assertEqual(replayed["device_starts"], starts)
        self.assertEqual(replayed["observation_capacity"], 512)
        self.assertFalse(replayed["observations_truncated"])
        self.assertFalse(replayed["ui_observations_truncated"])
        self.assertFalse(replayed["controls_pending_before_shutdown"])
        self.assertFalse(replayed["save_pending_before_shutdown"])
        self.assertEqual(replayed["accepted_note_on_commands"], 0)
        self.assertEqual(replayed["accepted_note_off_commands"], 0)
        for item in [*replayed["observations"], replayed["before_shutdown"]]:
            self.assertEqual(item["manual_notes"], [[], []])
            self.assertEqual(item["pedal_ids"], [])
        if running:
            self.assertTrue(replayed["observations"])
            self.assertGreater(audio["callback_count"], 0)
            self.assertGreater(audio["rendered_frames"], 0)
            self.assertGreater(session["frame_clock"], 0)
            for field in ("resolved_sequence", "last_applied_sequence"):
                self.assertGreaterEqual(replayed["before_shutdown"][field], replayed["last_submitted_sequence"])
            self.assertEqual(audio["device_name"], "Default output")
            self.assertEqual(audio["requested_device"], "")
        else:
            self.assertEqual(replayed["observations"], [])
            self.assertEqual(replayed["last_submitted_sequence"], 0)
            self.assertEqual(audio["requested_device"], INVALID_DEVICE)
            for field in ("callback_count", "rendered_frames", "sample_rate", "buffer_frames",
                          "channels", "sample_format", "buffer_bytes"):
                self.assertEqual(audio[field], 0, field)
            for field in ("frame_clock", "publication_revision", "resolved_sequence", "last_applied_sequence",
                          "discarded_commands", "maximum_observed_peak"):
                self.assertEqual(session[field], 0, field)

        named = data["library"]
        self.assertEqual(named["model"], "standalone-library-model-v1")
        self.assertEqual(Path(named["root"]), library.resolve())
        self.assertTrue(named["root_resolved"])
        self.assertEqual(named["root_reason"], "")
        self.assertEqual(named["observation_capacity"], 512)
        self.assertFalse(named["observations_truncated"])
        self.assertTrue(named["observations"])
        counters = ("submission_results", "control_intents", "control_posts", "submission_failures",
                    "prepare_notifications", "start_notifications", "stop_notifications",
                    "save_effects", "save_authorizations", "save_completions")
        previous = dict.fromkeys(counters, 0)
        previous_time = 0
        for item in named["observations"]:
            self.assertGreaterEqual(item["elapsed_ms"], previous_time)
            previous_time = item["elapsed_ms"]
            copied = item["state"]
            for field in counters:
                self.assertGreaterEqual(copied[field], previous[field], field)
            previous = copied
            self.assertFalse(copied["mutations_exhausted"])
            self.assertLessEqual(copied["save_authorizations"], copied["save_effects"])
            self.assertLessEqual(copied["save_completions"], copied["save_authorizations"])
        before, final = named["before_shutdown"], named["final"]
        self.assertIsNotNone(before)
        self.assertTrue(before["open"])
        self.assertEqual(before["commands_enabled"], running)
        self.assertFalse(final["commands_enabled"])
        self.assertEqual((before["prepare_notifications"], before["start_notifications"],
                          before["stop_notifications"]), (starts, starts, max(0, starts - 1)))
        self.assertEqual((final["prepare_notifications"], final["start_notifications"],
                          final["stop_notifications"]), (starts, starts, starts))
        self.assertEqual(final["operation"], before["operation"], "Shutdown changed a named receipt")
        for field in ("control_intents", "control_posts", "save_effects", "save_authorizations", "save_completions"):
            self.assertEqual(final[field], before[field], "Shutdown retried controls or storage")

    def assert_controls(self, run: StoppedRun, expected: dict, *, dirty: bool) -> None:
        self.assertEqual(run.data["controls"], expected)
        self.assertEqual(run.data["replay"]["before_shutdown"]["controls"], expected)
        self.assertEqual(run.data["replay"]["desired_controls_before_shutdown"], expected)
        self.assertEqual(run.before["actual_controls"], expected)
        self.assertEqual(run.before["desired_controls"], expected)
        self.assertEqual(run.before["legacy_dirty"], dirty)

    def assert_post_start_proof(self, run: StoppedRun, epoch: int, previous_posts: int) -> dict:
        # sync_registration_browser records these lifecycle/post facts directly;
        # they do not depend on sampling a short-lived callback state later.
        states = run.states
        paused = [state for state in states if state["prepare_notifications"] == epoch
                  and state["start_notifications"] == epoch - 1
                  and state["control_posts"] == previous_posts + 1]
        invalidated = [state for state in states if state["prepare_notifications"] == epoch
                       and state["start_notifications"] == epoch
                       and state["control_posts"] == previous_posts + 1]
        posted = [state for state in states if state["prepare_notifications"] == epoch
                  and state["start_notifications"] == epoch
                  and state["control_posts"] == previous_posts + 2
                  and state["control_basis"]["phase"] == "awaiting_acknowledgment"]
        self.assertTrue(paused, "A real paused restore must have its own copied post result")
        self.assertTrue(invalidated, "Start must invalidate that receipt before the new post")
        self.assertTrue(posted, "Require the distinct actual post-Start control receipt")
        old = paused[-1]["control_basis"]
        self.assertEqual(old["phase"], "awaiting_acknowledgment")
        self.assertGreater(old["submitted_sequence"], 0)
        self.assertEqual(invalidated[0]["control_basis"], {**old, "phase": "invalid"})
        new = posted[-1]["control_basis"]
        self.assertGreater(new["desired_revision"], old["desired_revision"])
        self.assertGreater(new["submitted_sequence"], old["submitted_sequence"])
        for state in (paused[-1], invalidated[0], posted[-1]):
            self.assertTrue(state["restore"]["pending"])
            self.assertEqual(state["restore"]["controls"], INITIAL_CONTROLS)
            self.assertFalse(state["save_availability"]["available"])
        proofs = [state for state in states
                  if state["control_basis"] == {**new, "phase": "proved"}
                  and not state["restore"]["pending"]]
        self.assertTrue(proofs, "The exact new revision and sequence must actually prove")
        for state in proofs:
            self.assertEqual(state["restore"]["desired_revision"], new["desired_revision"])
            self.assertEqual(state["restore"]["submitted_sequence"], new["submitted_sequence"])
            self.assertIsNone(state["restore"]["controls"])
            self.assertFalse(state["restore"]["superseded"])
            self.assertEqual(state["actual_controls"], INITIAL_CONTROLS)
            self.assertEqual(state["desired_controls"], INITIAL_CONTROLS)
        return {**new, "phase": "proved"}

    def test_stopped_load_and_disabled_named_actions_retain_unsubmitted_intention(self) -> None:
        entries = {TARGET_KEY: LIBRARY_STATE}
        with self.journey("stopped-endpoint", 1000, stopped_load_events(),
                          bad_device=True, recovered=False, starts=0, entries=entries) as run:
            self.assert_controls(run, UNPREPARED_CONTROLS, dirty=False)
            before = run.before
            self.assertEqual(run.files, entries)
            self.assertEqual((before["control_intents"], before["control_posts"]), (2, 0))
            self.assertEqual(before["control_basis"],
                             {"phase": "unsubmitted", "desired_revision": 2, "submitted_sequence": 0})
            self.assertTrue(before["restore"]["pending"])
            self.assertEqual(before["restore"]["origin"], "stopped_load")
            self.assertEqual(before["restore"]["controls"], INITIAL_CONTROLS)
            self.assertEqual(before["restore"]["desired_revision"], 2)
            self.assertEqual(before["restore"]["submitted_sequence"], 0)
            self.assertFalse(before["restore"]["superseded"])
            self.assertTrue(before["controls_pending"])
            self.assertEqual(before["name_draft"], "Recovered")
            self.assertEqual(before["focus"], "recall")
            self.assertEqual(before["selected_key"], TARGET_KEY)
            self.assertEqual(before["selected_preview"]["controls"], LIBRARY_CONTROLS)
            self.assertEqual(before["recall_availability"],
                             {"available": False, "outcome": "no_audio", "reason": "Start audio to recall"})
            for field in ("model_save_availability", "save_availability"):
                self.assertEqual(before[field], {"available": False, "outcome": "no_audio",
                                                 "reason": "Prepared audio controls are required to save"})
            for copied in [*run.states, before]:
                self.assertIsNone(copied["current"])
                self.assertIsNone(copied["operation"])
                self.assertEqual(copied["control_posts"], 0)
                for field in ("save_effects", "save_authorizations", "save_completions"):
                    self.assertEqual(copied[field], 0, field)
            self.assertTrue(any(state["restore"]["origin"] == "startup"
                                and state["control_intents"] == 1 for state in run.states))

    def test_explicit_default_apply_proves_stopped_load_before_save_and_recall(self) -> None:
        entries = {TARGET_KEY: LIBRARY_STATE}
        events = stopped_load_events() + tap(850, "Escape") + apply_default_events(950)
        # Reopening retains Recall focus and the complete Name draft. One
        # reverse Tab reaches Save; its successful commit selects Recovered.
        events += tap(2100, "R", "ctrl") + tap(2200, "Tab", "shift") + tap(2300, "Return")
        events += browser_tabs(2550, 4) + tap(2750, "Home")
        events += browser_tabs(2850, 4) + tap(3100, "Return")
        with self.journey("recover-save-recall", 3800, events, bad_device=True,
                          recovered=True, starts=1, entries=entries) as run:
            proof = self.assert_post_start_proof(run, 1, 0)
            self.assert_controls(run, REGISTRATION_CONTROLS, dirty=True)
            self.assertEqual(run.files, {**entries, "Recovered.b3registration": INITIAL_CANONICAL})
            self.assertEqual((run.before["control_intents"], run.before["control_posts"]), (5, 3))
            self.assertEqual(run.before["restore"]["origin"], "stopped_load")
            self.assertFalse(run.before["restore"]["pending"])
            for field in ("save_effects", "save_authorizations", "save_completions"):
                self.assertEqual(run.before[field], 1, field)
            saved = [state for state in run.states if state["operation"] is not None
                     and state["operation"]["id"] == 1 and state["operation"]["outcome"] == "saved"]
            self.assertTrue(saved)
            for state in saved:
                self.assertEqual(state["operation"]["sequence"], proof["submitted_sequence"])
                self.assertEqual(state["operation"]["kind"], "save_new")
                self.assertEqual(state["operation"]["target_key"], "Recovered.b3registration")
                self.assertFalse(state["restore"]["pending"])
                self.assertEqual(state["current"]["origin"], "acknowledged_save")
                self.assertFalse(state["legacy_dirty"])
            receipt = run.before["operation"]
            self.assertEqual((receipt["id"], receipt["kind"], receipt["phase"], receipt["outcome"]),
                             (2, "recall", "finished", "applied"))
            self.assertEqual(receipt["target_key"], TARGET_KEY)
            self.assertGreater(receipt["sequence"], proof["submitted_sequence"])
            self.assertEqual(run.before["control_basis"]["phase"], "proved")
            self.assertEqual(receipt["sequence"], run.before["control_basis"]["submitted_sequence"])
            self.assertEqual(run.before["current"], {"key": TARGET_KEY, "name": "Alpha",
                             "scope": REGISTRATION, "origin": "recall", "modified": False, "missing": False})
            before_prepare = [state for state in run.states if state["prepare_notifications"] == 0]
            self.assertTrue(any(state["focus"] == "recall" and state["name_draft"] == "Recovered"
                                for state in before_prepare))
            for state in before_prepare:
                self.assertEqual(state["control_posts"], 0)
                self.assertEqual(state["save_effects"], 0)
                self.assertIsNone(state["operation"])

    def test_second_prepare_invalidates_first_proof_before_a_second_named_save(self) -> None:
        events = name_and_save_events("First")
        events += tap(900, "Tab", "shift") + tap(940, "Tab", "shift")
        events += tap(980, "A", "ctrl") + [text_event(1030, "Second")] + tap(1100, "Escape")
        events += apply_default_events(1200)
        # Name focus/draft survive the close and real audio restart.
        events += tap(2100, "R", "ctrl") + tap(2200, "Tab") + tap(2250, "Tab")
        events += tap(2350, "Return")
        with self.journey("second-prepare", 3100, events, bad_device=False,
                          recovered=True, starts=2, entries={}) as run:
            first = self.assert_post_start_proof(run, 1, 0)
            second = self.assert_post_start_proof(run, 2, 2)
            self.assertGreater(second["desired_revision"], first["desired_revision"])
            self.assertGreater(second["submitted_sequence"], first["submitted_sequence"])
            invalid_old = [state for state in run.states if state["prepare_notifications"] == 2
                           and state["start_notifications"] == 1 and state["control_posts"] == 2]
            self.assertTrue(invalid_old, "Require the real Prepare boundary before its paused restore post")
            for state in invalid_old:
                self.assertEqual(state["control_basis"], {**first, "phase": "invalid"})
                self.assertFalse(state["save_availability"]["available"])
                self.assertTrue(state["restore"]["pending"])
                self.assertEqual(state["save_completions"], 1)
                self.assertEqual(state["current"]["key"], "First.b3registration")
            self.assert_controls(run, INITIAL_CONTROLS, dirty=False)
            self.assertEqual(run.files, {"First.b3registration": INITIAL_CANONICAL,
                                         "Second.b3registration": INITIAL_CANONICAL})
            self.assertEqual((run.before["control_intents"], run.before["control_posts"]), (5, 4))
            self.assertEqual(run.before["control_basis"], second)
            self.assertEqual(run.before["restore"]["origin"], "restart")
            self.assertFalse(run.before["restore"]["pending"])
            for field in ("save_effects", "save_authorizations", "save_completions"):
                self.assertEqual(run.before[field], 2, field)
            saved = [state["operation"] for state in run.states
                     if state["operation"] is not None and state["operation"]["outcome"] == "saved"]
            self.assertEqual({receipt["id"] for receipt in saved}, {1, 2})
            for receipt in saved:
                expected = first if receipt["id"] == 1 else second
                name = "First" if receipt["id"] == 1 else "Second"
                self.assertEqual(receipt["sequence"], expected["submitted_sequence"])
                self.assertEqual(receipt["target_key"], name + ".b3registration")
                self.assertEqual((receipt["kind"], receipt["phase"]), ("save_new", "finished"))
            self.assertEqual(run.before["current"], {"key": "Second.b3registration", "name": "Second",
                             "scope": REGISTRATION, "origin": "acknowledged_save",
                             "modified": False, "missing": False})


if __name__ == "__main__":
    unittest.main(verbosity=2)
