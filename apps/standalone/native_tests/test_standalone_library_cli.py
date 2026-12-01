#!/usr/bin/env python3
"""Actual native --library resolution and protected-destination acceptance.

Require an already built HAMMOND_STANDALONE_EXECUTABLE. Every invocation uses
explicit private paths, dummy SDL drivers, no hardware MIDI selection and the
existing nine-second child guard. Public test-side schemas/replay builders are
shared; expected controls, filenames and input bytes are independent literals.

Eight methods use at most ten child processes. The five protected destinations
share one 3400 ms replay; other windowed replays last 1100 or 1400 ms. Symlink
cases skip only after a private creation attempt proves lack of that capability.
Omitted --library is deliberately not invoked: this CLI offers no cross-platform
override of SDL_GetPrefPath, and the test must not access real user preferences.
"""

from __future__ import annotations

from contextlib import contextmanager
import errno
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from test_standalone_app import (
    SCHEMA, assert_no_midi_input, assert_presentation, assert_schema,
    reject_nonfinite, unique_object,
)
from test_standalone_midi_replay import MIDI_REPLAY_SCHEMA, UI_REPLAY_SCHEMA, replay_schema
from test_standalone_workflows import diagnostic_excerpt, replay, tap


PROCESS_TIMEOUT = 9.0
SIZE = (960, 700)
REGISTRATION = "Registration"

# A historical, noncanonical input: a named writer replacing this file with a
# canonical B3CONTROLS4 document would be detected even if its controls matched.
LEGACY_STATE = b"""B3CONTROLS3
expression 0.5
percussion enabled 1 harmonic third volume soft decay fast
pedal drawbars 2 7
manual upper selected A route_enabled 1
bank A 0 1 2 3 4 5 6 7 8
bank B 8 7 6 5 4 3 2 1 0
manual lower selected B route_enabled 0
bank A 1 3 5 7 0 2 4 6 8
bank B 8 6 4 2 0 7 5 3 1
end
"""
LEGACY_CONTROLS = {
    "manual_drawbars": [
        [[0, 1, 2, 3, 4, 5, 6, 7, 8], [8, 7, 6, 5, 4, 3, 2, 1, 0]],
        [[1, 3, 5, 7, 0, 2, 4, 6, 8], [8, 6, 4, 2, 0, 7, 5, 3, 1]],
    ],
    "selected_banks": [0, 1], "fixed_registrations": [0, 0],
    "preset_selections": [10, 0], "route_enabled": [True, False],
    "expression": 0.5, "pedal_drawbars": [2, 7],
    "percussion": {"enabled": True, "harmonic": 1, "volume": 1, "decay": 1},
}


def text_event(at_ms: int, text: str) -> tuple[int, str]:
    encoded = text.encode("ascii")
    if not 1 <= len(encoded) <= 31:
        raise ValueError("Fixture text must fit one SDL text event")
    return at_ms, "text_hex " + encoded.hex()


def open_and_refresh() -> list[tuple[int, str]]:
    events = tap(300, "R", "ctrl")
    # List, Name, Scope, Save new, Recall, Refresh: six distinct focus stops.
    for index in range(5):
        events += tap(440 + index * 40, "Tab")
    return events + tap(700, "Return")


def attempt_save(name: str) -> list[tuple[int, str]]:
    return (tap(300, "R", "ctrl") + tap(360, "Tab")
            + [text_event(420, name)] + tap(470, "Tab")
            + tap(520, "Tab") + tap(620, "Return"))


def tree_snapshot(root: Path) -> dict[str, tuple]:
    """Fingerprint the private namespace without following directory links."""
    result = {}
    pending = [root]
    while pending:
        for path in sorted(pending.pop().iterdir()):
            key = path.relative_to(root).as_posix()
            if path.is_symlink():
                result[key] = ("link", os.readlink(path))
            elif path.is_dir():
                result[key] = ("directory",)
                pending.append(path)
            elif path.is_file():
                payload = path.read_bytes()
                result[key] = ("file", len(payload), hashlib.sha256(payload).hexdigest())
            else:
                raise AssertionError(f"Unexpected nonregular private artifact: {key}")
    return result


class NativeLibraryCliAcceptance(unittest.TestCase):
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
        print("Library CLI executable SHA-256: " + cls.binary_hash, flush=True)

    @classmethod
    def tearDownClass(cls) -> None:
        print(f"Actual native library CLI subprocesses: {cls.invocations}", flush=True)
        if hashlib.sha256(cls.executable.read_bytes()).hexdigest() != cls.binary_hash:
            raise AssertionError("The native executable changed during acceptance")

    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="hammond-library-cli-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.cwd = self.root / "invocation"
        self.cwd.mkdir()

    def invoke(self, arguments: list[str], diagnostics: Path) -> subprocess.CompletedProcess:
        environment = dict(os.environ, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy")
        self.__class__.invocations += 1
        try:
            return subprocess.run(
                [str(self.executable), *arguments], cwd=self.cwd, env=environment,
                stdin=subprocess.DEVNULL, capture_output=True, encoding="utf-8",
                errors="strict", timeout=PROCESS_TIMEOUT, check=False,
            )
        except subprocess.TimeoutExpired as error:
            self.fail(f"Library CLI case exceeded the unchanged {PROCESS_TIMEOUT}s child guard: {error}\n"
                      + diagnostic_excerpt(diagnostics))

    @contextmanager
    def journey(self, library: str | Path, events: list[tuple[int, str]], *, duration: int = 1100,
                state: Path | None = None, input_path: Path | None = None,
                diagnostics: Path | None = None, screenshot: Path | None = None,
                midi_script: Path | None = None):
        state = state or self.root / "legacy controls.b3controls"
        input_path = input_path or self.root / "input.b3ui"
        diagnostics = diagnostics or self.root / "diagnostics.json"
        input_bytes = replay(duration, events).encode("ascii")
        state.write_bytes(LEGACY_STATE)
        input_path.write_bytes(input_bytes)
        arguments = ["--library", str(library), "--state", str(state),
                     "--input-script", str(input_path), "--diagnostics", str(diagnostics),
                     "--width", str(SIZE[0]), "--height", str(SIZE[1])]
        outputs = [diagnostics]
        if screenshot is not None:
            arguments += ["--screenshot", str(screenshot)]
            outputs.append(screenshot)
        if midi_script is not None:
            # The paired input is parsed and protected, but never connects to
            # even a synthetic endpoint or requests a real MIDI device.
            midi_script.write_bytes(f"B3MIDIREPLAY1\nduration_ms {duration}\n".encode("ascii"))
            arguments += ["--midi-script", str(midi_script)]
        for path in [state, input_path, *outputs, *([] if midi_script is None else [midi_script])]:
            path.relative_to(self.root)
        for path in outputs:
            self.assertFalse(path.exists(), "A requested output must begin absent")
        original = tree_snapshot(self.root)
        process = self.invoke(arguments, diagnostics)
        self.assertEqual(process.returncode, 0, f"stdout: {process.stdout}\nstderr: {process.stderr}\n"
                         + diagnostic_excerpt(diagnostics))
        self.assertEqual(process.stdout, "")
        self.assertEqual(process.stderr, "")
        self.assertTrue(diagnostics.is_file(), "The actual application must produce its diagnostics")
        data = json.loads(diagnostics.read_text(encoding="utf-8"),
                          object_pairs_hook=unique_object, parse_constant=reject_nonfinite)
        try:
            schema = dict(SCHEMA)
            schema["replay"] = replay_schema(data["replay"], UI_REPLAY_SCHEMA)
            if midi_script is not None:
                schema["midi_replay"] = replay_schema(data["midi_replay"], MIDI_REPLAY_SCHEMA)
            assert_schema(self, data, schema)
            assert_presentation(self, data)
            self.assertEqual(data["schema_version"], 3)
            self.assertEqual(data["application"], "hammond_standalone")
            self.assertEqual(data["state_path"], str(state))
            self.assertEqual(data["errors"], {"count": 0, "last": ""})
            self.assertEqual(data["runtime"]["video_driver"], "dummy")
            self.assertEqual(data["runtime"]["renderer"], "software")
            self.assertGreater(data["runtime"]["rendered_images"], 0)
            self.assertEqual(data["runtime"]["screenshot_written"], screenshot is not None)
            self.assertEqual(data["audio"]["driver"], "dummy")
            self.assertTrue(data["audio"]["running_before_shutdown"])
            self.assertGreater(data["audio"]["callback_count"], 0)
            self.assertEqual(data["controls"], LEGACY_CONTROLS)
            self.assertEqual(data["replay"]["duration_ms"], duration)
            self.assertEqual(data["replay"]["scheduled_events"], len(events))
            self.assertEqual(data["replay"]["pushed_events"], len(events))
            for field in ("completed", "delivered", "passed", "final_acknowledged"):
                self.assertTrue(data["replay"][field], field)
            for field in ("accepted_note_on_commands", "accepted_note_off_commands"):
                self.assertEqual(data["replay"][field], 0, field)
            if midi_script is None:
                assert_no_midi_input(self, data)
            else:
                self.assert_disconnected_midi_script(data, duration)
            library_data = data["library"]
            self.assertEqual(library_data["model"], "standalone-library-model-v1")
            self.assertEqual(library_data["observation_capacity"], 512)
            self.assertFalse(library_data["observations_truncated"])
            self.assertTrue(library_data["observations"])
            before, final = library_data["before_shutdown"], library_data["final"]
            self.assertIsNotNone(before)
            self.assertTrue(before["open"])
            self.assertEqual(before["desired_controls"], LEGACY_CONTROLS)
            self.assertEqual(before["actual_controls"], LEGACY_CONTROLS)
            self.assertEqual(before["control_basis"]["phase"], "proved")
            self.assertFalse(before["restore"]["pending"])
            self.assertFalse(before["controls_pending"])
            self.assertFalse(before["legacy_dirty"])
            self.assertEqual((before["control_intents"], before["control_posts"]), (3, 2))
            self.assertEqual(final["operation"], before["operation"])
            for field in ("save_effects", "save_authorizations", "save_completions"):
                self.assertEqual(final[field], before[field], "Shutdown must not retry storage")
            after = tree_snapshot(self.root)
            expected_outputs = {path.relative_to(self.root).as_posix() for path in outputs}
            self.assertEqual(set(after), set(original) | expected_outputs,
                             "No fallback root, recursive parent, named file or staging residue is allowed")
            for key, signature in original.items():
                self.assertEqual(after[key], signature, f"Existing private input changed: {key}")
            self.assertEqual(state.read_bytes(), LEGACY_STATE)
            self.assertEqual(input_path.read_bytes(), input_bytes)
            yield data
        except (AssertionError, KeyError, TypeError, ValueError) as error:
            raise AssertionError(f"{type(error).__name__}: {error}\n" + diagnostic_excerpt(data)) from error

    def assert_disconnected_midi_script(self, data: dict, duration: int) -> None:
        midi, scripted = data["midi"], data["midi_replay"]
        self.assertEqual(midi["source"], "synthetic-replay")
        self.assertEqual((midi["requested_port"], midi["port_name"], midi["generation"]), ("", "", 0))
        self.assertFalse(midi["active_before_shutdown"])
        self.assertFalse(midi["active_after_shutdown"])
        self.assertTrue(midi["quiescent_after_shutdown"])
        for field, value in midi["device"].items():
            self.assertEqual(value, 0, f"No native MIDI device is allowed: {field}")
        self.assertEqual(midi["discovery"]["requests"], 0)
        self.assertEqual(scripted["duration_ms"], duration)
        for field in ("completed", "delivered", "passed", "final_acknowledged"):
            self.assertTrue(scripted[field], field)
        for field in ("scheduled_events", "delivered_events", "scheduled_packets", "offered_packets",
                      "accepted_packets", "dropped_packets", "connect_events", "connections_started",
                      "disconnect_events", "failure_count"):
            self.assertEqual(scripted[field], 0, field)
        self.assertFalse(scripted["connected_before_shutdown"])
        self.assertFalse(scripted["connected_after_shutdown"])

    def assert_root(self, data: dict, expected: Path) -> dict:
        library = data["library"]
        self.assertTrue(library["root_resolved"])
        self.assertEqual(library["root_reason"], "")
        self.assertEqual(Path(library["root"]), expected.resolve())
        self.assertTrue(Path(library["root"]).is_absolute())
        return library["before_shutdown"]

    def assert_no_storage(self, before: dict) -> None:
        self.assertIsNone(before["operation"])
        self.assertIsNone(before["current"])
        for field in ("save_effects", "save_authorizations", "save_completions"):
            self.assertEqual(before[field], 0, field)

    def assert_invalid_root(self, data: dict, reason: str) -> None:
        library, before = data["library"], data["library"]["before_shutdown"]
        self.assertFalse(library["root_resolved"])
        self.assertEqual(library["root"], "")
        self.assertEqual(library["root_reason"], reason)
        self.assertEqual(before["catalog"]["status"], "invalid_root")
        self.assertEqual(before["catalog"]["reason"], reason)
        self.assertTrue(before["catalog"]["stale"])
        self.assertFalse(before["catalog"]["complete"])
        self.assertEqual(before["catalog"]["row_count"], 0)
        self.assertFalse(before["save_availability"]["available"])
        self.assertEqual(before["save_availability"]["outcome"], "catalog_unavailable")
        self.assert_no_storage(before)

    def directory_symlink(self, link: Path, target: Path) -> None:
        try:
            link.symlink_to(target, target_is_directory=True)
        except NotImplementedError as error:
            self.skipTest(f"Private directory-symlink creation is unsupported: {error}")
        except OSError as error:
            unsupported = {errno.EPERM, errno.EACCES, errno.ENOSYS,
                           getattr(errno, "ENOTSUP", -1), getattr(errno, "EOPNOTSUPP", -1)}
            if error.errno in unsupported or getattr(error, "winerror", None) == 1314:
                self.skipTest(f"Private directory-symlink capability unavailable: {error}")
            raise

    def test_library_missing_empty_and_duplicate_values_reject_before_side_effects(self) -> None:
        paths = {option: self.root / filename for option, filename in (
            ("--state", "state.b3controls"), ("--input-script", "input.b3ui"),
            ("--midi-script", "midi.b3midi"), ("--diagnostics", "diagnostics.json"),
            ("--screenshot", "screenshot.bmp"),
        )}
        for option, path in paths.items():
            path.write_bytes(("unread CLI sentinel for " + option).encode("ascii") + b"\x00\xff")
        arguments = [value for option, path in paths.items() for value in (option, str(path))]
        first, second = self.cwd / "first library", self.cwd / "second library"
        original = tree_snapshot(self.root)
        cases = (
            (["--library"], "Missing value for --library"),
            (["--library", ""], "Missing value for --library"),
            (["--library", str(first), "--library", str(second)], "Repeated option: --library"),
        )
        for suffix, error in cases:
            with self.subTest(arguments=suffix):
                process = self.invoke(arguments + suffix, paths["--diagnostics"])
                self.assertEqual(process.returncode, 2, process.stdout + process.stderr)
                self.assertEqual(process.stdout, "")
                self.assertEqual(process.stderr, f"hammond_standalone: {error}\n")
                self.assertEqual(tree_snapshot(self.root), original)

    def test_relative_root_uses_invocation_cwd_with_independent_custom_state(self) -> None:
        library = self.cwd / "local registrations"
        library.mkdir()
        (library / "From cwd.b3registration").write_bytes(LEGACY_STATE)
        state_directory = self.root / "state location"
        state_directory.mkdir()
        decoy = state_directory / "local registrations"
        decoy.mkdir()
        (decoy / "Wrong location.b3registration").write_bytes(b"decoy must never be scanned")
        with self.journey("local registrations", open_and_refresh(),
                          state=state_directory / "legacy.b3controls") as data:
            before = self.assert_root(data, library)
            self.assertEqual(before["catalog"]["generation"], 2)
            self.assertEqual(before["catalog"]["status"], "ready")
            self.assertEqual(before["catalog"]["entries"], [
                {"key": "From cwd.b3registration", "valid": True, "status": 0, "scope": REGISTRATION},
            ])
            self.assertEqual(before["selected_preview"]["controls"], LEGACY_CONTROLS)
            self.assert_no_storage(before)

    def test_open_and_refresh_missing_root_do_not_create_it(self) -> None:
        library = self.cwd / "missing registrations"
        with self.journey("missing registrations", open_and_refresh()) as data:
            before = self.assert_root(data, library)
            self.assertEqual(before["catalog"], {
                "generation": 2, "stale": False, "complete": True,
                "status": "missing_directory", "reason": "Library directory is missing; Save new may create it",
                "row_count": 0, "candidate_count": 0, "directory_items": 0,
                "warning_count": 0, "entries": [],
            })
            self.assertFalse(library.exists())
            self.assertIsNone(before["selected_key"])
            self.assert_no_storage(before)

    def test_nondirectory_root_is_unavailable_without_fallback_creation(self) -> None:
        library = self.cwd / "ordinary file"
        library.write_bytes(b"library root is a file\x00\xff")
        with self.journey(library, attempt_save("Blocked"), duration=1400) as data:
            self.assert_invalid_root(data, "Library root must be a directory")

    def test_missing_parent_save_fails_without_creating_parent_or_fallback(self) -> None:
        library = self.cwd / "absent parent" / "registrations"
        with self.journey(library, attempt_save("ParentBlocked"), duration=1400) as data:
            before = self.assert_root(data, library)
            # Resolution admits an absent suffix; parent existence is checked
            # by explicit Save. A missing scan alone is not an I/O failure.
            self.assertEqual(before["catalog"]["status"], "missing_directory")
            self.assertTrue(before["catalog"]["complete"])
            operation = before["operation"]
            self.assertIsNotNone(operation)
            self.assertEqual((operation["kind"], operation["phase"], operation["outcome"]),
                             ("save_new", "finished", "save_failed"))
            self.assertEqual(operation["target_key"], "ParentBlocked.b3registration")
            self.assertEqual(operation["reason"], "Library parent directory does not exist or is unavailable")
            self.assertEqual(data["status"], operation["reason"])
            self.assertEqual((before["save_effects"], before["save_authorizations"], before["save_completions"]),
                             (1, 0, 1))
            self.assertIsNone(before["current"])
            self.assertFalse(library.parent.exists())

    def test_existing_symlink_ancestor_resolves_to_its_private_directory(self) -> None:
        ancestor = self.root / "actual ancestor"
        ancestor.mkdir()
        library = ancestor / "registrations"
        library.mkdir()
        (library / "Linked.b3registration").write_bytes(LEGACY_STATE)
        self.directory_symlink(self.cwd / "linked ancestor", ancestor)
        with self.journey("linked ancestor/registrations", open_and_refresh()) as data:
            before = self.assert_root(data, library)
            self.assertEqual(before["catalog"]["status"], "ready")
            self.assertEqual(before["catalog"]["entries"], [
                {"key": "Linked.b3registration", "valid": True, "status": 0, "scope": REGISTRATION},
            ])
            self.assertEqual(before["selected_preview"]["controls"], LEGACY_CONTROLS)
            self.assert_no_storage(before)

    def test_unresolved_root_link_is_unavailable_and_not_replaced(self) -> None:
        library, target = self.cwd / "unresolved library", self.root / "missing link target"
        self.directory_symlink(library, target)
        with self.journey(library, attempt_save("Blocked"), duration=1400) as data:
            self.assert_invalid_root(data, "Library root is an unresolved link or unavailable path")
            self.assertTrue(library.is_symlink())
            self.assertFalse(target.exists())

    def test_save_new_protects_all_five_configured_application_paths(self) -> None:
        library = self.cwd / "protected registrations"
        library.mkdir()
        state = library / "GuardState.B3REGISTRATION"
        input_path = library / "GuardInput.B3REGISTRATION"
        midi_script = library / "GuardMidi.B3REGISTRATION"
        diagnostics = library / "GuardDiagnostics.b3registration"
        screenshot = library / "GuardImage.b3registration"
        names = ("GuardState", "GuardInput", "GuardMidi", "GuardDiagnostics", "GuardImage")
        events = attempt_save(names[0])
        for index, name in enumerate(names[1:], 1):
            at = 620 + 560 * index
            events += (tap(at - 300, "Tab", "shift") + tap(at - 260, "Tab", "shift")
                       + tap(at - 220, "A", "ctrl") + [text_event(at - 160, name)]
                       + tap(at - 120, "Tab") + tap(at - 80, "Tab") + tap(at, "Return"))
        # Uppercase suffixes are deliberately outside the case-sensitive
        # catalog. Their portable case aliases must reach ProtectedPath rather
        # than merely triggering the ordinary existing-entry name guard.
        with self.journey(library, events, duration=3400, state=state, input_path=input_path,
                          midi_script=midi_script, diagnostics=diagnostics, screenshot=screenshot) as data:
            before = self.assert_root(data, library)
            terminal = {}
            states = [item["state"] for item in data["library"]["observations"]] + [before]
            for observed in states:
                operation = observed["operation"]
                if operation is None or operation["phase"] != "finished":
                    continue
                previous = terminal.setdefault(operation["id"], operation)
                self.assertEqual(operation, previous, "A completed refusal must retain its receipt")
            self.assertEqual(set(terminal), {1, 2, 3, 4, 5})
            for identifier, name in enumerate(names, 1):
                operation = terminal[identifier]
                self.assertEqual((operation["kind"], operation["phase"], operation["outcome"]),
                                 ("save_new", "finished", "save_failed"))
                self.assertEqual(operation["target_name"], name)
                self.assertEqual(operation["target_key"], name + ".b3registration")
                self.assertEqual(operation["target_scope"], REGISTRATION)
                self.assertIn("protected", operation["reason"].lower())
                self.assertLessEqual(len(operation["reason"].encode("utf-8")), 256)
                self.assertGreater(operation["sequence"], 0)
            self.assertEqual((before["save_effects"], before["save_authorizations"], before["save_completions"]),
                             (5, 0, 5))
            self.assertEqual(before["catalog"]["status"], "empty")
            self.assertEqual(before["catalog"]["directory_items"], 3)
            self.assertEqual(before["catalog"]["candidate_count"], 0)
            self.assertEqual(before["catalog"]["row_count"], 0)
            self.assertIsNone(before["current"])
            self.assertEqual(before["name_draft"], "GuardImage")
            self.assertEqual(data["status"], terminal[5]["reason"])
            self.assertEqual({path.name for path in library.iterdir()}, {
                "GuardState.B3REGISTRATION", "GuardInput.B3REGISTRATION", "GuardMidi.B3REGISTRATION",
                "GuardDiagnostics.b3registration", "GuardImage.b3registration",
            })
            self.assertEqual(midi_script.read_bytes(), b"B3MIDIREPLAY1\nduration_ms 3400\n")
            # The diagnostic output was parsed against the complete shared
            # schema above. The other reserved output must remain a real BMP,
            # even though both explicitly selected filenames use library suffixes.
            pixels = screenshot.read_bytes()
            self.assertGreaterEqual(len(pixels), 54)
            self.assertEqual(pixels[:2], b"BM")
            size, reserved1, reserved2, offset = struct.unpack_from("<IHHI", pixels, 2)
            header, width, height, planes, bits, compression = struct.unpack_from("<IiiHHI", pixels, 14)
            self.assertEqual((size, reserved1, reserved2), (len(pixels), 0, 0))
            self.assertIn(header, (40, 108, 124))
            self.assertGreaterEqual(offset, 14 + header)
            self.assertEqual((width, abs(height), planes), (*SIZE, 1))
            self.assertIn(bits, (24, 32))
            self.assertIn(compression, (0, 3))
            self.assertEqual(len(pixels) - offset, ((width * bits + 31) // 32) * 4 * abs(height))
            self.assertEqual(data["presentation"]["screenshot"]["overlay"], "registration")


if __name__ == "__main__":
    unittest.main(verbosity=2)
