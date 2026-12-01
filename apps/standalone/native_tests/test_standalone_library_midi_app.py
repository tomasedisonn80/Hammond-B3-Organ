#!/usr/bin/env python3
"""Paired browser/MIDI journeys through the actual native SDL application.

An already built HAMMOND_STANDALONE_EXECUTABLE is required. Both replay files,
the legacy state, library and diagnostics are private; SDL drivers are explicitly
dummy and every child keeps the established nine-second deadline. Only public
test-side schemas and literal replay builders are shared with existing tests.

These scripts establish observed command/receipt order, not a deterministic
unacknowledged callback interleaving. Equal wall-clock timestamps do not order
the two replay pumps. Pending CC11 at Recall is reported only when the retained
library observations actually show it. Held-note and clock observations do not
expose source phase or percussion envelope/readiness history.
"""

from __future__ import annotations

from contextlib import contextmanager
from copy import deepcopy
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest

from test_standalone_app import (
    SCHEMA, assert_expression_calibration, assert_presentation, assert_schema,
    reject_nonfinite, unique_object,
)
from test_standalone_midi_replay import (
    MIDI_REPLAY_SCHEMA, RESULT_SCHEMA, UI_REPLAY_SCHEMA, bytes_event, click,
    held, replay_schema, script, tap, tabs,
)
from test_standalone_workflows import diagnostic_excerpt


PROCESS_TIMEOUT = 9.0
SIZE = (960, 700)
REGISTRATION = "Registration"
PERFORMANCE = "Performance - current controls"

# Independent state/control literals: no production parser, serializer, merge,
# decoder, geometry or model is used to construct the musical expectations.
LIVE_STATE = b"""B3CONTROLS4
registration_catalog atlas-chapel-nominal-v1 sha256 c9f1dd2d4287448325834f66f3998f4c32a41f84bc7ec7216e7b72ebcbf722cf
expression 0.375
percussion enabled 1 harmonic third volume soft decay fast
pedal drawbars 8 0
manual upper selected B fixed_registration none route_enabled 1
bank A 0 1 2 3 4 5 6 7 8
bank B 8 8 8 0 0 0 0 0 0
manual lower selected B fixed_registration none route_enabled 1
bank A 1 3 5 7 0 2 4 6 8
bank B 0 0 8 0 0 0 0 0 0
end
"""
LIVE_CONTROLS = {
    "manual_drawbars": [
        [[0, 1, 2, 3, 4, 5, 6, 7, 8], [8, 8, 8, 0, 0, 0, 0, 0, 0]],
        [[1, 3, 5, 7, 0, 2, 4, 6, 8], [0, 0, 8, 0, 0, 0, 0, 0, 0]],
    ],
    "selected_banks": [1, 1], "fixed_registrations": [0, 0],
    "preset_selections": [11, 11], "route_enabled": [True, True],
    "expression": 0.375, "pedal_drawbars": [8, 0],
    "percussion": {"enabled": True, "harmonic": 1, "volume": 1, "decay": 1},
}
TARGET_STATE = b"""B3CONTROLS4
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
TARGET_CONTROLS = {
    "manual_drawbars": [
        [[8, 6, 4, 2, 0, 1, 3, 5, 7], [7, 5, 3, 1, 0, 2, 4, 6, 8]],
        [[2, 4, 6, 8, 1, 3, 5, 7, 0], [0, 7, 5, 3, 1, 8, 6, 4, 2]],
    ],
    "selected_banks": [1, 0], "fixed_registrations": [6, 8],
    "preset_selections": [6, 0], "route_enabled": [True, False],
    "expression": 0.75, "pedal_drawbars": [6, 1],
    "percussion": {"enabled": False, "harmonic": 0, "volume": 0, "decay": 0},
}


def expression(controls: dict, value: float) -> dict:
    result = deepcopy(controls)
    result["expression"] = value
    return result


def text_event(at: int, value: str) -> tuple[int, str]:
    encoded = value.encode("ascii")
    if not 1 <= len(encoded) <= 31:
        raise ValueError("A literal SDL text event must fit its 31-byte payload")
    return at, "text_hex " + encoded.hex()


@dataclass(frozen=True)
class PairedRun:
    data: dict

    @property
    def before(self) -> dict:
        return self.data["library"]["before_shutdown"]

    @property
    def states(self) -> list[dict]:
        return [item["state"] for item in self.data["library"]["observations"]]

    @property
    def midi(self) -> dict:
        return self.data["midi_replay"]


class NativeLibraryMidiAppAcceptance(unittest.TestCase):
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
        print(f"Library/MIDI executable SHA-256: {cls.binary_hash}", flush=True)
        configured_evidence = os.environ.get("HAMMOND_STANDALONE_LIBRARY_MIDI_EVIDENCE", "")
        cls.evidence = Path(configured_evidence).resolve() if configured_evidence else None
        if cls.evidence is not None:
            cls.evidence.mkdir(parents=True, exist_ok=True)

    @classmethod
    def tearDownClass(cls) -> None:
        print(f"Actual native library/MIDI subprocesses: {cls.invocations}", flush=True)
        if hashlib.sha256(cls.executable.read_bytes()).hexdigest() != cls.binary_hash:
            raise AssertionError("The native executable changed during acceptance")

    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="hammond-library-midi-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.sequence = 0

    @contextmanager
    def journey(self, duration: int, ui_events: list[tuple[int, str]],
                midi_events: list[tuple[int, str]], entries: dict[str, bytes]):
        self.sequence += 1
        directory = self.root / f"run-{self.sequence}"
        directory.mkdir()
        state_path = directory / "legacy controls.b3controls"
        ui_path = directory / "browser input.b3ui"
        midi_path = directory / "MIDI input.b3midi"
        report_path = directory / "diagnostics.json"
        library_path = directory / "named registrations"
        library_path.mkdir()
        for name, contents in entries.items():
            (library_path / name).write_bytes(contents)
        state_path.write_bytes(LIVE_STATE)
        ui_source = script("B3UIREPLAY1", duration, ui_events)
        midi_source = script("B3MIDIREPLAY1", duration, midi_events)
        ui_path.write_bytes(ui_source)
        midi_path.write_bytes(midi_source)
        command = [str(self.executable), "--state", str(state_path),
                   "--library", str(library_path), "--input-script", str(ui_path),
                   "--midi-script", str(midi_path), "--diagnostics", str(report_path),
                   "--width", str(SIZE[0]), "--height", str(SIZE[1])]
        environment = dict(os.environ, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy")
        process, data, elapsed = None, None, 0.0
        self.__class__.invocations += 1
        started = time.monotonic()
        try:
            process = subprocess.run(command, cwd=directory, env=environment,
                                     stdin=subprocess.DEVNULL, capture_output=True,
                                     encoding="utf-8", errors="strict", check=False,
                                     timeout=PROCESS_TIMEOUT)
            elapsed = time.monotonic() - started
            self.assertEqual(process.returncode, 0)
            self.assertEqual(process.stdout, "")
            self.assertEqual(process.stderr, "")
            self.assertTrue(report_path.is_file(), "The app must emit the requested diagnostics")
            data = json.loads(report_path.read_text(encoding="utf-8"),
                              object_pairs_hook=unique_object, parse_constant=reject_nonfinite)
            self.assert_common(data, duration, ui_events, midi_events, state_path, library_path)
            self.assertEqual(state_path.read_bytes(), LIVE_STATE, "Browser/MIDI work rewrote legacy state")
            self.assertEqual(ui_path.read_bytes(), ui_source)
            self.assertEqual(midi_path.read_bytes(), midi_source)
            actual_entries = {}
            for path in library_path.iterdir():
                self.assertTrue(path.is_file(), f"Unexpected library residue: {path.name}")
                self.assertFalse(path.is_symlink())
                actual_entries[path.name] = path.read_bytes()
            self.assertEqual(actual_entries, entries, "Recall/edit/Close must leave named files untouched")
            self.assertEqual({path.name for path in directory.iterdir()}, {
                state_path.name, ui_path.name, midi_path.name, report_path.name, library_path.name,
            })
            yield PairedRun(data)
        except Exception as error:
            elapsed = time.monotonic() - started
            output = "" if process is None else process.stdout + "\n" + process.stderr
            details = diagnostic_excerpt(data if data is not None else report_path)
            raise AssertionError(
                f"{self._testMethodName}: {type(error).__name__}: {error}\n"
                f"Child guard: {PROCESS_TIMEOUT}s; observed wall: {elapsed:.3f}s\n"
                f"Command: {command!r}\n{output}\n"
                f"UI input:\n{ui_source.decode('ascii')}"
                f"MIDI input:\n{midi_source.decode('ascii')}\n{details}"
            ) from error
        finally:
            if self.evidence is not None:
                destination = self.evidence / f"{self._testMethodName}-{self.sequence}"
                shutil.copytree(directory, destination)
                (destination / "process.json").write_text(json.dumps({
                    "command": command, "elapsed_seconds": elapsed,
                    "executable_sha256": self.binary_hash,
                    "environment": {"SDL_AUDIODRIVER": "dummy", "SDL_VIDEODRIVER": "dummy"},
                    "returncode": None if process is None else process.returncode,
                    "stdout": None if process is None else process.stdout,
                    "stderr": None if process is None else process.stderr,
                }, indent=2) + "\n", encoding="utf-8")

    def assert_common(self, data: dict, duration: int, ui_events: list,
                      midi_events: list, state_path: Path, library_path: Path) -> None:
        schema = dict(SCHEMA)
        schema["replay"] = replay_schema(data["replay"], UI_REPLAY_SCHEMA)
        schema["midi_replay"] = replay_schema(data["midi_replay"], MIDI_REPLAY_SCHEMA)
        assert_schema(self, data, schema)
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
        self.assertFalse(runtime["screenshot_written"])
        self.assertEqual(audio["driver"], "dummy")
        self.assertTrue(audio["open_before_shutdown"])
        self.assertTrue(audio["running_before_shutdown"])
        self.assertGreater(audio["callback_count"], 0)
        self.assertEqual(audio["rendered_frames"], audio["callback_count"] * audio["buffer_frames"])
        self.assertEqual(audio["last_render_status"], "ok")
        self.assertEqual(audio["last_lifecycle_status"], "ok")
        for field in ("render_failures", "format_failures", "overrange_failures", "overrange_samples",
                      "nonfinite_failures", "nonfinite_samples"):
            self.assertEqual(audio[field], 0, field)
        self.assertTrue(session["snapshot_available"])
        self.assertTrue(session["prepared"])
        self.assertFalse(session["running_after_shutdown"])
        self.assertFalse(session["held_after_shutdown"])
        self.assertEqual(session["frame_clock"], audio["rendered_frames"])
        self.assertGreater(session["frame_clock"], 0)
        for field in ("recovery_count", "queue_overflows", "rejected_commands", "fault_flags"):
            self.assertEqual(session[field], 0, field)
        # Joined shutdown may discard three redundant MIDI scoped releases and
        # one UI release; the pre-shutdown copies below must already be proved.
        self.assertLessEqual(session["discarded_commands"], 4)
        self.assertFalse(data["smoke"]["requested"])

        midi, replayed, ui = data["midi"], data["midi_replay"], data["replay"]
        self.assertEqual(midi["source"], "synthetic-replay")
        self.assertEqual(midi["channels"], {"upper": 1, "lower": 2, "pedals": 3})
        self.assertTrue(midi["active_before_shutdown"])
        self.assertFalse(midi["active_after_shutdown"])
        self.assertTrue(midi["quiescent_after_shutdown"])
        self.assertTrue(midi["diagnostics_stable_after_shutdown"])
        for field in ("startup_failed", "shutdown_failed", "release_pending"):
            self.assertFalse(midi[field], field)
        for field in ("submit_failures", "open_failures", "fault_retirements", "session_recoveries_observed"):
            self.assertEqual(midi[field], 0, field)
        self.assertEqual(midi["retirements"], 1, "Browser activity must not retire MIDI")
        self.assertEqual(midi["release_batches"], 1)
        self.assertEqual(midi["release_commands_accepted"], 3)
        self.assertEqual(midi["drain_budget"], 32)
        self.assertLessEqual(midi["maximum_drained_per_turn"], 32)
        for field, value in midi["device"].items():
            self.assertEqual(value, 0, f"Synthetic replay unexpectedly used a native device: {field}")
        assert_expression_calibration(self, midi["expression_calibration"], final=True,
                                      active=False, pre_shutdown_active=True)
        packet_count = sum(action.startswith("bytes ") for _, action in midi_events)
        self.assertEqual(midi["decoder"]["packets"], packet_count)
        self.assertEqual(midi["decoder"]["actions"], packet_count)
        self.assertEqual(midi["decoder"]["epochs"], 1)
        for field in ("unsupported", "unmapped_channels", "out_of_range", "malformed",
                      "inactive", "timestamp_regressions"):
            self.assertEqual(midi["decoder"][field], 0, field)
        self.assertEqual(midi["inbox"]["accepted_packets"], packet_count)
        self.assertEqual(midi["inbox"]["popped_packets"], packet_count)
        for field in ("pending_packets", "invalid_size_packets", "faulted_packets",
                      "overflow_events", "discarded_packets", "fault_bits"):
            self.assertEqual(midi["inbox"][field], 0, field)
        for field in ("completed", "delivered", "passed", "final_acknowledged",
                      "snapshot_available_before_shutdown", "session_running_before_shutdown",
                      "connected_before_shutdown"):
            self.assertTrue(replayed[field], field)
        for field in ("faulted_before_shutdown", "connected_after_shutdown", "pending_connect_before_shutdown",
                      "release_pending_before_shutdown", "controls_pending_before_shutdown",
                      "save_pending_before_shutdown", "observations_truncated"):
            self.assertFalse(replayed[field], field)
        for field in ("failure_count", "pending_packets_before_shutdown", "ignored_while_closed",
                      "rejected_packets", "dropped_packets", "discarded_queued_packets",
                      "intentional_backend_faults", "intentional_overflow_faults"):
            self.assertEqual(replayed[field], 0, field)
        self.assertEqual(replayed["duration_ms"], duration)
        self.assertEqual(replayed["scheduled_events"], len(midi_events))
        self.assertEqual(replayed["delivered_events"], len(midi_events))
        for field in ("scheduled_packets", "offered_packets", "accepted_packets"):
            self.assertEqual(replayed[field], packet_count, field)
        self.assertEqual(replayed["connections_started"], 1)
        self.assertEqual(replayed["device_starts"], 1)
        self.assertEqual(replayed["observation_capacity"], 8704)
        self.assertTrue(replayed["observations"])
        self.assertFalse(ui["ui_observations_truncated"])
        self.assertEqual(ui["ui_observation_capacity"], 512)
        self.assertEqual(ui["duration_ms"], duration)
        self.assertEqual(ui["scheduled_events"], len(ui_events))
        self.assertEqual(ui["pushed_events"], len(ui_events))
        for field in ("completed", "delivered", "passed"):
            self.assertTrue(ui[field], field)
        for field in RESULT_SCHEMA:
            self.assertEqual(ui[field], replayed[field], field)
        for field in ("resolved_sequence", "last_applied_sequence"):
            self.assertGreaterEqual(replayed["before_shutdown"][field], replayed["last_submitted_sequence"])
        last_elapsed = 0
        for item in replayed["observations"]:
            self.assertGreaterEqual(item["elapsed_ms"], last_elapsed)
            last_elapsed = item["elapsed_ms"]
            self.assertIn(item["overlay"], ("none", "registration"))
            self.assertEqual(item["error_count"], 0)
            assert_expression_calibration(self, item["expression_calibration"])

        library = data["library"]
        self.assertEqual(library["model"], "standalone-library-model-v1")
        self.assertTrue(library["root_resolved"])
        self.assertEqual(Path(library["root"]), library_path.resolve())
        self.assertEqual(library["root_reason"], "")
        self.assertEqual(library["observation_capacity"], 512)
        self.assertFalse(library["observations_truncated"])
        self.assertTrue(library["observations"])
        before, final = library["before_shutdown"], library["final"]
        self.assertIsNotNone(before)
        self.assertEqual((before["prepare_notifications"], before["start_notifications"],
                          before["stop_notifications"]), (1, 1, 0))
        self.assertEqual((final["prepare_notifications"], final["start_notifications"],
                          final["stop_notifications"]), (1, 1, 1))
        self.assertEqual(before["control_basis"]["phase"], "proved")
        self.assertTrue(before["observation_fresh"])
        self.assertFalse(before["controls_pending"])
        self.assertFalse(before["restore"]["pending"])
        self.assertIsNone(before["restore"]["controls"])
        self.assertEqual(final["operation"], before["operation"])
        for state in [*(item["state"] for item in library["observations"]), before]:
            self.assertEqual(state["submission_failures"], 0)
            self.assertFalse(state["mutations_exhausted"])
            for field in ("save_effects", "save_authorizations", "save_completions"):
                self.assertEqual(state[field], 0, field)
            if state["native_text_input_active"]:
                self.assertTrue(state["open"])
                self.assertEqual(state["focus"], "name")
        for field in ("control_intents", "control_posts", "save_effects"):
            self.assertEqual(final[field], before[field], "Shutdown replayed an old control operation")
        # Initial SDL HIDDEN/FOCUS_LOST may submit genuine UI releases. Do not
        # equate all submission_results with control_posts across startup.
        frames = [frame["inspection"]["frame_clock"] for frame in data["presentation"]["observations"]
                  if frame["inspection"]["snapshot_available"]]
        self.assertEqual(frames, sorted(frames), "Browsing/Recall reset the copied processing clock")

    def assert_controls(self, run: PairedRun, expected: dict) -> None:
        self.assertEqual(run.data["controls"], expected)
        self.assertEqual(run.midi["before_shutdown"]["controls"], expected)
        self.assertEqual(run.midi["desired_controls_before_shutdown"], expected)
        self.assertEqual(run.before["desired_controls"], expected)
        self.assertEqual(run.before["actual_controls"], expected)
        self.assertEqual(run.before["legacy_dirty"], expected != LIVE_CONTROLS)

    def post_states(self, run: PairedRun) -> list[dict]:
        """Retain each real whole-control post, including equal-value Recall."""
        result, previous = [], 0
        for state in run.states:
            count = state["control_posts"]
            self.assertGreaterEqual(count, previous)
            if count != previous:
                self.assertEqual(count, previous + 1, "A control post lacks its copied observation")
                self.assertGreater(state["control_basis"]["submitted_sequence"], 0)
                result.append(state)
                previous = count
        self.assertEqual(previous, run.before["control_posts"])
        self.assertEqual(run.before["control_intents"], previous + 1,
                         "Only the initial staged legacy intent lacks a real post")
        identities = [(state["control_basis"]["desired_revision"],
                       state["control_basis"]["submitted_sequence"]) for state in result]
        for previous_identity, identity in zip(identities, identities[1:]):
            self.assertGreater(identity[0], previous_identity[0])
            self.assertGreater(identity[1], previous_identity[1])
        return result

    def assert_receipt(self, run: PairedRun, key: str, scope: str,
                       *, modified: bool = False, outcomes: tuple[str, ...] = ("applied",)) -> dict:
        operation = run.before["operation"]
        self.assertIsNotNone(operation)
        self.assertEqual(operation["id"], 1)
        self.assertEqual(operation["kind"], "recall")
        self.assertEqual(operation["phase"], "finished")
        self.assertEqual(operation["target_key"], key)
        self.assertEqual(operation["target_name"], key.rsplit(".", 1)[0])
        self.assertEqual(operation["target_scope"], scope)
        self.assertIn(operation["outcome"], outcomes)
        self.assertGreater(operation["sequence"], 0)
        records = [state for state in run.states if state["operation"] is not None]
        self.assertTrue(records)
        self.assertTrue(any(state["operation"]["phase"] == "awaiting_acknowledgment"
                            and state["operation"]["outcome"] == "accepted" for state in records))
        terminal = False
        for state in records:
            receipt = state["operation"]
            for field in ("id", "kind", "target_key", "target_name", "target_scope", "sequence"):
                self.assertEqual(receipt[field], operation[field], f"Retargeted receipt field {field}")
            if terminal or receipt["phase"] == "finished":
                self.assertEqual(receipt, operation, "A terminal operation changed or was revived")
                terminal = True
        self.assertTrue(terminal)
        if operation["outcome"] == "applied":
            self.assertEqual(run.before["current"], {
                "key": key, "name": key.rsplit(".", 1)[0], "scope": scope,
                "origin": "recall", "modified": modified, "missing": False,
            })
        else:
            self.assertEqual(operation["outcome"], "superseded")
            self.assertIsNone(run.before["current"], "A superseded first Recall became current")
        return operation

    def assert_held(self, run: PairedRun, notes: tuple, on: int, off: int) -> None:
        self.assertEqual(held(run.midi["before_shutdown"]), notes)
        self.assertEqual(run.midi["accepted_note_on_commands"], on)
        self.assertEqual(run.midi["accepted_note_off_commands"], off)

    def assert_never_lost(self, run: PairedRun, required: tuple) -> None:
        seen = False
        for item in [*run.midi["observations"], run.midi["before_shutdown"]]:
            present = all(set(wanted).issubset(actual) for wanted, actual in zip(required, held(item)))
            if present:
                seen = True
            if seen:
                self.assertTrue(present, "An established note disappeared without its scripted release")
        self.assertTrue(seen, "The required held notes were never observed")

    def test_midi_and_original_ui_owner_survive_edit_equal_recall_and_close(self) -> None:
        ui = [(100, "key_down A none 0")] + tap(300, "R", "ctrl") + tap(380, "Tab")
        ui += [text_event(450, "A W S"), (500, "key_down D none 0")]
        ui += click(900, 844, 630) + tap(1200, "Escape")
        ui += [(1300, "key_up A ctrl+alt+meta"), (1320, "key_down D none 1"),
               (1350, "key_up D none"), (1700, "key_down D none 0"), (1800, "key_up D none")]
        midi = [(0, "connect"), bytes_event(160, 0x90, 60, 100),
                bytes_event(160, 0x90, 67, 100), bytes_event(160, 0x91, 64, 100),
                bytes_event(160, 0x92, 36, 100), bytes_event(620, 0x91, 69, 100),
                bytes_event(680, 0x80, 67, 0), bytes_event(740, 0xB0, 11, 95),
                # Release MIDI C while the original UI C still owns its pitch;
                # reacquire MIDI C before the later original UI key Up.
                bytes_event(1000, 0x80, 60, 0), bytes_event(1250, 0x90, 60, 100),
                bytes_event(1400, 0x81, 64, 0), bytes_event(1450, 0x90, 72, 100),
                bytes_event(1520, 0xB2, 11, 32), bytes_event(1550, 0x80, 60, 0),
                bytes_event(1580, 0x81, 69, 0), bytes_event(1610, 0x82, 36, 0),
                bytes_event(1650, 0x80, 72, 0)]
        phases = (
            (800, ((60,), (64, 69), (1,)), 6, 1, True),
            (1120, ((60,), (64, 69), (1,)), 6, 2, True),
            (1460, ((60, 72), (69,), (1,)), 8, 4, False),
            (1950, ((), (), ()), 9, 9, False),
        )
        for duration, notes, on, off, opened in phases:
            with self.subTest(endpoint_ms=duration):
                with self.journey(duration, [event for event in ui if event[0] < duration],
                                  [event for event in midi if event[0] < duration],
                                  {"Sustain.b3registration": LIVE_STATE}) as run:
                    wanted = expression(LIVE_CONTROLS, 95 / 127 if duration < 1520 else 32 / 127)
                    self.assert_controls(run, wanted)
                    self.assert_held(run, notes, on, off)
                    self.assertEqual(run.before["open"], opened)
                    self.assertEqual(run.before["name_draft"], "A W S")
                    expected_posts = [LIVE_CONTROLS, LIVE_CONTROLS, expression(LIVE_CONTROLS, 95 / 127)]
                    if duration > 900:
                        expected_posts.append(expression(LIVE_CONTROLS, 95 / 127))
                        self.assert_receipt(run, "Sustain.b3registration", REGISTRATION)
                    else:
                        self.assertIsNone(run.before["operation"])
                        self.assertIsNone(run.before["current"])
                    if duration > 1520:
                        expected_posts.append(expression(LIVE_CONTROLS, 32 / 127))
                    self.assertEqual([state["desired_controls"] for state in self.post_states(run)], expected_posts)
                    self.assertEqual(run.data["midi"]["parameter_messages"], 1 if duration < 1520 else 2)
                    if duration < 1550:
                        self.assert_never_lost(run, ((60,), (), (1,)))
                    if duration < 1200:
                        self.assertTrue(any(state["native_text_input_active"] and state["name_draft"] == "A W S"
                                            for state in run.states))
                    else:
                        self.assertFalse(run.before["native_text_input_active"])
                    for item in [*run.midi["observations"], run.midi["before_shutdown"]]:
                        self.assertEqual(item["controls"]["percussion"], LIVE_CONTROLS["percussion"],
                                         "Browse/equal Recall changed the retained percussion settings")

    def test_explicit_scopes_use_latest_cc11_or_saved_expression_with_held_notes(self) -> None:
        midi = [(0, "connect"), bytes_event(100, 0x90, 60, 100),
                bytes_event(100, 0x91, 64, 100), bytes_event(100, 0x92, 36, 100),
                bytes_event(180, 0xB0, 11, 18), bytes_event(550, 0xB1, 11, 81),
                bytes_event(1650, 0xB2, 11, 44)]
        ui = tap(300, "R", "ctrl") + tap(380, "Tab")
        ui += [text_event(450, "Live CC11")] + click(950, 844, 630)
        for scope, suffix in ((REGISTRATION, ".b3registration"), (PERFORMANCE, ".b3performance")):
            for duration in (1450, 1950):
                with self.subTest(scope=scope, endpoint_ms=duration):
                    key = "Target" + suffix
                    with self.journey(duration, ui, [event for event in midi if event[0] < duration],
                                      {key: TARGET_STATE}) as run:
                        recalled = expression(TARGET_CONTROLS, 81 / 127) if scope == REGISTRATION else TARGET_CONTROLS
                        later_cc = duration > 1650
                        wanted = expression(TARGET_CONTROLS, 44 / 127) if later_cc else recalled
                        self.assert_controls(run, wanted)
                        self.assert_held(run, ((60,), (64,), (1,)), 3, 0)
                        self.assert_never_lost(run, ((60,), (64,), (1,)))
                        operation = self.assert_receipt(run, key, scope,
                                                        modified=later_cc and scope == PERFORMANCE)
                        self.assertEqual(run.before["selected_preview"]["controls"], TARGET_CONTROLS)
                        self.assertEqual(run.before["name_draft"], "Live CC11")
                        self.assertEqual(run.data["midi"]["parameter_messages"], 3 if later_cc else 2)
                        expected_posts = [LIVE_CONTROLS, LIVE_CONTROLS,
                                          expression(LIVE_CONTROLS, 18 / 127),
                                          expression(LIVE_CONTROLS, 81 / 127), recalled]
                        if later_cc:
                            expected_posts.append(wanted)
                            # The full journey must actually prove Recall before
                            # the later controller edit. Its terminal receipt is
                            # unchanged as Modified follows the scope comparison.
                            self.assertTrue(any(state["operation"] == operation and
                                                state["control_basis"]["submitted_sequence"] == operation["sequence"]
                                                and state["current"] is not None and not state["current"]["modified"]
                                                for state in run.states))
                        self.assertEqual([state["desired_controls"] for state in self.post_states(run)],
                                         expected_posts)

    def test_same_time_cc11_and_later_ui_edit_follow_observed_receipt_order(self) -> None:
        ui = tap(300, "R", "ctrl") + tabs(400, 4)
        ui += [(900, "key_down Return none 0"), (901, "key_down Return none 1"),
               (904, "key_up Return none")] + tap(1050, "Escape")
        # Literal Upper preset B is an ordinary UI control intention after
        # Close. A later CC11 must merge it without reviving older fixed F#.
        ui += click(1450, 154, 469)
        midi = [(0, "connect"), bytes_event(100, 0x90, 60, 100),
                bytes_event(100, 0x91, 64, 100), bytes_event(100, 0x92, 36, 100),
                bytes_event(180, 0xB0, 11, 32), bytes_event(900, 0xB0, 11, 100),
                bytes_event(1750, 0xB0, 11, 45)]
        for scope, suffix in ((REGISTRATION, ".b3registration"), (PERFORMANCE, ".b3performance")):
            with self.subTest(scope=scope):
                key = "Ordered" + suffix
                with self.journey(2200, ui, midi, {key: TARGET_STATE}) as run:
                    wanted = expression(TARGET_CONTROLS, 45 / 127)
                    wanted["fixed_registrations"] = [0, 8]
                    wanted["preset_selections"] = [11, 0]
                    self.assert_controls(run, wanted)
                    self.assert_held(run, ((60,), (64,), (1,)), 3, 0)
                    self.assert_never_lost(run, ((60,), (64,), (1,)))
                    operation = self.assert_receipt(run, key, scope, modified=True,
                                                    outcomes=("applied", "superseded"))
                    posts = self.post_states(run)
                    self.assertEqual(len(posts), 7)
                    self.assertEqual([state["desired_controls"] for state in posts[:2]],
                                     [LIVE_CONTROLS, LIVE_CONTROLS])
                    current = deepcopy(LIVE_CONTROLS)
                    remaining_cc = [32 / 127, 100 / 127, 45 / 127]
                    recalled = edited = False
                    recall_basis = None
                    for state in posts[2:]:
                        if state["control_basis"]["submitted_sequence"] == operation["sequence"]:
                            self.assertFalse(recalled)
                            current = expression(TARGET_CONTROLS, current["expression"]) if scope == REGISTRATION else deepcopy(TARGET_CONTROLS)
                            recalled = True
                            recall_basis = state["control_basis"]
                        else:
                            next_cc = expression(current, remaining_cc[0]) if remaining_cc else None
                            next_ui = deepcopy(current)
                            next_ui["fixed_registrations"] = [0, 8]
                            next_ui["preset_selections"] = [11, 0]
                            if state["desired_controls"] == next_cc:
                                current = next_cc
                                remaining_cc.pop(0)
                            else:
                                self.assertTrue(recalled and not edited,
                                                "An unexpected control post replaced a newer intention")
                                current = next_ui
                                edited = True
                        self.assertEqual(state["desired_controls"], current,
                                         "A whole-control merge used stale fields or the wrong recall scope")
                    self.assertTrue(recalled and edited)
                    self.assertEqual(remaining_cc, [])
                    self.assertEqual(current, wanted)
                    self.assertGreater(run.before["control_basis"]["desired_revision"], recall_basis["desired_revision"])
                    self.assertGreater(run.before["control_basis"]["submitted_sequence"], operation["sequence"])
                    first_newer = next(state for state in run.states
                                       if state["operation"] is not None and state["control_basis"]["desired_revision"]
                                       > recall_basis["desired_revision"])
                    self.assertEqual(first_newer["operation"], operation,
                                     "A newer intent left a stale operation pending for later revival")
                    if operation["outcome"] == "applied":
                        self.assertTrue(any(state["operation"] == operation and
                                            state["control_basis"]["desired_revision"] == recall_basis["desired_revision"]
                                            for state in run.states),
                                        "Applied was not observed before the newer intention")
                    recall_index = next(index for index, state in enumerate(run.states)
                                        if state["operation"] is not None)
                    self.assertGreater(recall_index, 0)
                    preceding = run.states[recall_index - 1]
                    pending_cc_observed = (preceding["controls_pending"] and
                                           preceding["control_basis"]["phase"] == "awaiting_acknowledgment" and
                                           preceding["desired_controls"]["expression"] in (32 / 127, 100 / 127) and
                                           preceding["actual_controls"]["expression"] != preceding["desired_controls"]["expression"])
                    print(f"Observed {scope} receipt: {operation['outcome']}; "
                          f"pending CC11 in preceding copied state: {pending_cc_observed}", flush=True)
                    self.assertEqual(run.data["midi"]["parameter_messages"], 3)
                    self.assertFalse(run.before["open"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
