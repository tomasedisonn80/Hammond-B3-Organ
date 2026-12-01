#!/usr/bin/env python3
"""One externally observed, unchanged Intel CTest; never an acceptance gate.

This helper is the sole reaper of its Owned children. It deliberately uses
wait4 (and records the OS resource result) rather than Popen.poll/wait, which
would discard that result. No thread or SIGCHLD handler reaps these children.
Signals are restricted to an unreaped direct child or its newly owned session.
"""

from __future__ import annotations

import ctypes
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import resource
import shlex
import shutil
import signal
import subprocess
import sys
import time
import traceback
import xml.etree.ElementTree as ET


BASE = "5cc712455726a97286f346d472480af237a511a8"
BASE_TREE = "ea27acf09ce2bc569a3e2a2dc187b0765c1e7608"
BRANCH = "refs/heads/developer/prealpha-intel-preset-diagnostic"
TARGET = "test_standalone_preset_raster"
EXPECTED_COMPILER_VERSION = "17.0.0.17000013"
ADDITIONS = {
    ".github/workflows/intel-preset-diagnostic.yml",
    "tools/diagnostics/intel_preset_sample.py",
}
RECEIPT = "docs/development/2026-12-01-prealpha/reports/local-qualification.json"
ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build-standalone"
OUT = ROOT / "intel-preset-diagnostic-evidence"
BINARY = BUILD / "apps/standalone" / TARGET
SAMPLE = "/usr/bin/sample"
SAMPLE_SECONDS = 5
SAMPLE_INTERVAL_MS = 10
SAMPLER_WATCHDOG_SECONDS = 12
ASSOCIATION_SECONDS = 3
# A broken CTest supervisor must not hang the monitor. This is an error-only
# outer watchdog, not a fixture allowance or substitute for generated TIMEOUT=30.
SUPERVISOR_WATCHDOG_SECONDS = 45
RESOURCE_FIELDS = "pid=,ppid=,pgid=,etime=,time=,utime=,stime=,%cpu=,rss=,vsz=,state=,majflt=,minflt=,nvcsw=,nivcsw="
STAGE = ""


def utc() -> str:
    return dt.datetime.now(dt.timezone.utc).isoformat()


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def normalized_uuid(value: str) -> str:
    compact = value.replace("-", "").lower()
    require(bool(re.fullmatch(r"[0-9a-f]{32}", compact)), "invalid Mach-O UUID")
    return compact


def save(name: str, value: object) -> None:
    (OUT / name).write_text(json.dumps(value, sort_keys=True, indent=2) + "\n")


def append(name: str, value: object) -> None:
    with (OUT / name).open("a") as stream:
        stream.write(json.dumps(value, sort_keys=True) + "\n")
        stream.flush()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def usage(r: object) -> dict:
    return {key: getattr(r, key) for key in (
        "ru_utime", "ru_stime", "ru_maxrss", "ru_ixrss", "ru_idrss", "ru_isrss",
        "ru_minflt", "ru_majflt", "ru_nswap", "ru_inblock", "ru_oublock",
        "ru_msgsnd", "ru_msgrcv", "ru_nsignals", "ru_nvcsw", "ru_nivcsw")}


class Owned:
    """An exact unreaped Popen child; PID cannot be reused before our wait4."""

    def __init__(self, argv: list[str], label: str, env: dict | None = None):
        serial = len(list(OUT.glob("command-*.json")))
        self.prefix = f"command-{serial:04d}-{label}"
        self.log = OUT / (self.prefix + ".log")
        self.stream = self.log.open("xb")
        self.start = time.monotonic()
        self.record = {"stage": STAGE, "argv": argv, "cwd": str(ROOT),
                       "started_utc": utc(), "stdout_stderr": self.log.name,
                       "exit_code": None, "signals": []}
        save(self.prefix + ".json", self.record)
        try:
            self.process = subprocess.Popen(
                argv, cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                stdout=self.stream, stderr=subprocess.STDOUT,
                start_new_session=True)
        except BaseException:
            self.stream.close()
            self.record["launch_error"] = traceback.format_exc()
            save(self.prefix + ".json", self.record)
            raise
        self.pid = self.process.pid
        self.record["pid"] = self.pid
        self.record["session"] = self.pid
        save(self.prefix + ".json", self.record)

    def poll(self) -> int | None:
        if self.process.returncode is not None:
            return self.process.returncode
        try:
            child, status, used = os.wait4(self.pid, os.WNOHANG)
        except ChildProcessError as error:
            # Never signal a PID after ownership/reaping becomes uncertain.
            self.process.returncode = 255
            self.record["ownership_error"] = str(error)
            self.finish()
            raise RuntimeError("lost ownership of an exact child") from error
        if child:
            self.process.returncode = os.waitstatus_to_exitcode(status)
            self.record["wait_status"] = status
            self.record["rusage_as_returned_by_wait4"] = usage(used)
            self.finish()
        return self.process.returncode

    def finish(self) -> None:
        self.stream.close()
        self.record.update(exit_code=self.process.returncode, ended_utc=utc(),
                           wall_seconds=time.monotonic() - self.start)
        save(self.prefix + ".json", self.record)

    def stop(self, reason: str, group: bool = False) -> None:
        self.record["cleanup_reason"] = reason
        for sig in (signal.SIGTERM, signal.SIGKILL):
            if self.poll() is not None:
                break
            # poll() returning None leaves our child unreaped; no other reaper
            # exists here. Its PID cannot be assigned to an unrelated process.
            if group:
                require(os.getpgid(self.pid) == self.pid and
                        os.getsid(self.pid) == self.pid, "owned session changed")
                os.killpg(self.pid, sig)
            else:
                os.kill(self.pid, sig)
            self.record["signals"].append({"signal": int(sig), "utc": utc(),
                                           "owned_session": group})
            until = time.monotonic() + 2
            while self.poll() is None and time.monotonic() < until:
                time.sleep(0.05)
        save(self.prefix + ".json", self.record)
        require(self.poll() is not None, "owned child did not stop after bounded cleanup")


def command(argv: list[str], label: str, timeout: float = 30,
            check: bool = True, env: dict | None = None) -> Owned:
    print(f"[{STAGE}] {shlex.join(argv)}", flush=True)
    child = Owned(argv, label, env)
    while child.poll() is None:
        if time.monotonic() - child.start > timeout:
            child.stop("command watchdog", group=True)
            raise RuntimeError(f"command timed out: {label}")
        time.sleep(0.05)
    if check:
        require(child.process.returncode == 0,
                f"{label} returned {child.process.returncode}; see {child.log.name}")
    return child


def git(*args: str) -> bytes:
    return command(["git", *args], "git").log.read_bytes()


def source_guard(phase: str) -> dict:
    require(git("rev-parse", BASE + "^{tree}").decode().strip() == BASE_TREE,
            "immutable base tree differs")
    head = git("rev-parse", "HEAD").decode().strip()
    require(head == os.environ["GITHUB_SHA"], "event/checkout identity mismatch")
    require(git("show", "-s", "--format=%P", "HEAD").decode().strip() == BASE,
            "diagnostic must be a single commit directly on the frozen base")
    delta = git("diff", "--no-renames", "--name-status", BASE, "HEAD").decode().splitlines()
    require(set(delta) == {"A\t" + path for path in ADDITIONS},
            "only the two reviewed diagnostic additions may differ from base")
    git("diff", "--no-ext-diff", "--exit-code", "HEAD", "--")
    git("diff", "--cached", "--no-ext-diff", "--exit-code", "HEAD", "--")
    entries = []
    errors = []
    raw_tree = git("ls-tree", "-rz", BASE)
    for entry in raw_tree.split(b"\0"):
        if not entry:
            continue
        header, raw_name = entry.split(b"\t", 1)
        mode, kind, blob = header.decode().split()
        name = os.fsdecode(raw_name)
        require(kind == "blob", "unsupported non-blob base entry: " + name)
        path = ROOT / name
        if mode == "120000" and path.is_symlink():
            raw = os.fsencode(os.readlink(path))
        else:
            require(path.is_file() and not path.is_symlink(), "missing/changed input: " + name)
            raw = path.read_bytes()
        actual_blob = hashlib.sha1(b"blob " + str(len(raw)).encode() + b"\0" + raw).hexdigest()
        row = {"path": name, "mode": mode, "base_git_blob": blob,
               "actual_git_blob": actual_blob, "bytes": len(raw),
               "sha256": hashlib.sha256(raw).hexdigest()}
        entries.append(row)
        if blob != actual_blob:
            errors.append(name)
    receipt = json.loads((ROOT / RECEIPT).read_text())
    names = set(receipt["source_envelope"]["inputs"])
    require(len(names) == 707, "qualified source-envelope path count changed")
    by_name = {row["path"]: row for row in entries}
    require(names <= by_name.keys(), "qualified source input missing from immutable tree")
    # The historical receipt contributes its path set, not its old digests:
    # the two successor Windows changes are bound to 5cc7124 above.
    record = {"phase": phase, "base": BASE, "base_tree": BASE_TREE,
              "head": head, "head_tree": git("rev-parse", "HEAD^{tree}").decode().strip(),
              "qualified_input_count": 707,
              "qualified_inputs": [by_name[name] for name in sorted(names)],
              "all_base_files": entries, "mismatches": errors,
              "diagnostic_additions": {name: digest(ROOT / name) for name in sorted(ADDITIONS)}}
    save("source-" + phase + ".json", record)
    require(not errors, "working source differs from immutable base: " + repr(errors))
    return record


def prepared_binary_inputs() -> dict:
    files = [BUILD / "CMakeCache.txt", BUILD / "compile_commands.json", BINARY]
    files += sorted(BUILD.rglob("*.o")) + sorted(BUILD.rglob("*.a"))
    files += sorted((BUILD / "generated").rglob("*"))
    return {str(p.relative_to(BUILD)): {"bytes": p.stat().st_size, "sha256": digest(p)}
            for p in files if p.is_file() and not p.is_symlink()}


def proc_path(pid: int) -> str:
    lib = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
    lib.proc_pidpath.argtypes = [ctypes.c_int, ctypes.c_void_p, ctypes.c_uint32]
    lib.proc_pidpath.restype = ctypes.c_int
    buf = ctypes.create_string_buffer(4096)
    size = lib.proc_pidpath(pid, buf, len(buf))
    return os.fsdecode(buf.value) if size > 0 else ""


def process_rows(label: str) -> list[dict]:
    result = command(["/bin/ps", "-A", "-ww", "-o", "pid=,ppid=,pgid=,lstart=,comm="],
                     label, timeout=1)
    rows = []
    for line in result.log.read_text(errors="replace").splitlines():
        parts = line.split(None, 8)
        require(len(parts) == 9, "unrecognized ps identity row: " + line)
        rows.append({"pid": int(parts[0]), "ppid": int(parts[1]), "pgid": int(parts[2]),
                     "started": " ".join(parts[3:8]), "comm": parts[8]})
    return rows


def prepare() -> None:
    require(platform.system() == "Darwin" and platform.machine() == "x86_64",
            "this diagnostic is exclusively native macOS Intel")
    require(os.environ.get("GITHUB_EVENT_NAME") == "push" and
            os.environ.get("GITHUB_REF") == BRANCH, "wrong event or branch")
    require(os.environ.get("GITHUB_RUN_ATTEMPT") == "1", "reruns are not admitted")
    require(os.environ.get("RUNNER_OS") == "macOS" and os.environ.get("RUNNER_ARCH") == "X64",
            "unexpected runner architecture")
    require(sys.version_info[:2] == (3, 12), "Python 3.12 is required")
    require(hasattr(os, "wait4"), "exact-child wait4 resource collection unavailable")
    for key in ("CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "DYLD_INSERT_LIBRARIES",
                "ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "CTEST_TEST_TIMEOUT"):
        require(not os.environ.get(key), "unexpected execution/build environment: " + key)
    require(not BUILD.exists(), "requires a fresh build directory")
    source_guard("initial")
    save("runner.json", {"utc": utc(), "platform": platform.platform(),
         "machine": platform.machine(), "python": sys.version,
         "environment": {key: os.environ.get(key) for key in (
             "GITHUB_SHA", "GITHUB_REF", "GITHUB_RUN_ID", "GITHUB_RUN_ATTEMPT",
             "RUNNER_OS", "RUNNER_ARCH", "RUNNER_NAME", "ImageOS", "ImageVersion",
             "HAMMOND_CI_MIDI", "HAMMOND_CI_MIDI_BACKEND", "SDL_AUDIODRIVER", "SDL_VIDEODRIVER")}})
    for argv, label in (
        (["/usr/bin/sw_vers"], "os"), (["/usr/bin/uname", "-a"], "uname"),
        (["/usr/sbin/sysctl", "hw.model", "hw.machine", "hw.ncpu", "hw.memsize", "machdep.cpu.brand_string"], "hardware"),
        (["/usr/bin/xcodebuild", "-version"], "xcode"),
        (["/usr/bin/clang", "--version"], "clang"), (["/usr/bin/clang++", "--version"], "clangxx"),
        (["cmake", "--version"], "cmake"), (["ctest", "--version"], "ctest-version"),
        (["/bin/ps", "-L"], "ps-keywords")):
        command(argv, label)
    actual_python = proc_path(os.getpid())
    require(bool(actual_python) and Path(actual_python).is_file(),
            "proc_pidpath cannot resolve the running monitor")
    save("monitor-executable.json", {"sys_executable": sys.executable,
         "actual_process_path": actual_python, "sha256": digest(Path(actual_python))})
    command(["/bin/ps", "-p", str(os.getpid()), "-o", RESOURCE_FIELDS],
            "resource-syntax-preflight", timeout=5)
    usage_run = command([SAMPLE], "sample-usage", timeout=5, check=False)
    man_env = dict(os.environ, MANPAGER="cat", PAGER="cat", TERM="dumb")
    man_run = command(["/usr/bin/man", "sample"], "sample-man", timeout=5, check=False, env=man_env)
    docs = usage_run.log.read_text(errors="replace") + man_run.log.read_text(errors="replace")
    while "\b" in docs:
        next_docs = re.sub(r"[^\n]\x08", "", docs)
        if next_docs == docs:
            break
        docs = next_docs
    checks = {word: word.lower() in docs.lower() for word in
              ("usage", "duration", "interval", "millisecond", "-file", "-mayDie")}
    save("sampler-preflight.json", {"tool": SAMPLE, "sha256": digest(Path(SAMPLE)),
         "usage_exit_code": usage_run.process.returncode, "man_exit_code": man_run.process.returncode,
         "confirmed_terms": checks, "uses_wait": False, "target_form": "numeric exact-child PID",
         "duration_seconds": SAMPLE_SECONDS, "interval_milliseconds": SAMPLE_INTERVAL_MS})
    require(all(checks.values()), "sample syntax/units unavailable: no fixture execution is admitted")
    # No sample of a target occurs during preflight; access/symbol failures later
    # are diagnostic failures, retained without a second attachment or retry.
    process_rows("processes-before-build")
    (BUILD / ".cmake/api/v1/query").mkdir(parents=True)
    (BUILD / ".cmake/api/v1/query/codemodel-v2").touch()


def acquire() -> None:
    for dependency in ("sdl2", "rtmidi"):
        dest = str(Path(os.environ["RUNNER_TEMP"]) / ("hammond-" + dependency))
        tool = "tools/acquire_" + dependency + ".py"
        command([sys.executable, tool, "--destination", dest], dependency + "-acquire", timeout=600)
        command([sys.executable, tool, "--verify-existing", dest], dependency + "-verify", timeout=120)


def configure() -> None:
    temp = Path(os.environ["RUNNER_TEMP"])
    command(["cmake", "-S", ".", "-B", str(BUILD), "-G", "Unix Makefiles",
        "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON",
        "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
        "-DPython3_EXECUTABLE=" + os.environ["PYTHON_EXECUTABLE"],
        "-DHAMMOND_BUILD_STANDALONE=ON", "-DHAMMOND_BUILD_VST3=OFF",
        "-DHAMMOND_SDL2_ROOT=" + str(temp / "hammond-sdl2"),
        "-DHAMMOND_ENABLE_MIDI=ON", "-DHAMMOND_RTMIDI_ROOT=" + str(temp / "hammond-rtmidi"),
        "-DCMAKE_INSTALL_BINDIR=bin", "-DCMAKE_INSTALL_DATADIR=share"], "configure", timeout=600)


def verify_configuration() -> None:
    cache = {}
    for line in (BUILD / "CMakeCache.txt").read_text().splitlines():
        if line and not line.startswith(("#", "//")) and ":" in line and "=" in line:
            key, value = line.split("=", 1)
            cache[key.split(":", 1)[0]] = value
    expected = {"CMAKE_GENERATOR": "Unix Makefiles", "CMAKE_BUILD_TYPE": "Release",
        "BUILD_TESTING": "ON", "HAMMOND_BUILD_STANDALONE": "ON", "HAMMOND_BUILD_VST3": "OFF",
        "HAMMOND_ENABLE_MIDI": "ON", "HAMMOND_ENABLE_SANITIZERS": "OFF",
        "CMAKE_C_FLAGS": "", "CMAKE_CXX_FLAGS": "",
        "CMAKE_C_FLAGS_RELEASE": "-O3 -DNDEBUG", "CMAKE_CXX_FLAGS_RELEASE": "-O3 -DNDEBUG"}
    require(all(cache.get(k) == v for k, v in expected.items()), "Release cache differs from expected normal configuration")
    compiler_info = {}
    for language in ("C", "CXX"):
        matches = list(BUILD.glob("CMakeFiles/*/CMake" + language + "Compiler.cmake"))
        require(len(matches) == 1, "ambiguous compiler record")
        raw = matches[0].read_text()
        fields = dict(re.findall(r'^set\(CMAKE_' + language + r'_(COMPILER|COMPILER_ID|COMPILER_VERSION) "([^"]*)"\)', raw, re.M))
        require(fields.get("COMPILER_ID") == "AppleClang" and
                fields.get("COMPILER_VERSION") == EXPECTED_COMPILER_VERSION,
                "compiler drift: stop and retain it before CTest")
        require(fields["COMPILER"] == ("/usr/bin/clang" if language == "C" else "/usr/bin/clang++"), "compiler path differs")
        compiler_info[language] = fields
        shutil.copy2(matches[0], OUT / matches[0].name)
    sdl_config = BUILD / "_sdl2/include-config-release/SDL2/SDL_config.h"
    macros = dict(re.findall(r"^#define (SDL_(?:AUDIO|VIDEO)_DRIVER_\w+)\s+([^\r\n]+)", sdl_config.read_text(), re.M))
    require(all(macros.get(k, "").strip() == "1" for k in (
        "SDL_VIDEO_DRIVER_COCOA", "SDL_AUDIO_DRIVER_COREAUDIO", "SDL_VIDEO_DRIVER_DUMMY", "SDL_AUDIO_DRIVER_DUMMY")), "native SDL backend missing")
    shutil.copy2(sdl_config, OUT / "SDL_config-Release.h")
    capability = json.loads((BUILD / "generated/standalone-capabilities.json").read_text())
    require(capability["midi"]["enabled"] is True and capability["midi"]["backend"] == "CoreMIDI", "wrong MIDI backend")
    reply = BUILD / ".cmake/api/v1/reply"
    index = json.loads(sorted(reply.glob("index-*.json"))[-1].read_text())
    model = json.loads((reply / index["reply"]["codemodel-v2"]["jsonFile"]).read_text())
    configurations = [x for x in model["configurations"] if x["name"] == "Release"]
    require(len(configurations) == 1, "missing unique Release codemodel")
    targets = {x["name"]: x for x in configurations[0]["targets"]}
    retained = {}
    for name in (TARGET, "hammond_standalone_support", "hammond_standalone_drawing", "hammond_rtmidi"):
        retained[name] = json.loads((reply / targets[name]["jsonFile"]).read_text())
    definitions = lambda name: {d["define"] for g in retained[name].get("compileGroups", []) for d in g.get("defines", [])}
    require("HAMMOND_HAS_RTMIDI=1" in definitions("hammond_standalone_support"), "MIDI support not compiled")
    api = {x.split("=", 1)[0] for x in definitions("hammond_rtmidi")}
    require(api & {"__MACOSX_CORE__", "__LINUX_ALSA__", "__WINDOWS_MM__", "__RTMIDI_DUMMY__", "__UNIX_JACK__"} == {"__MACOSX_CORE__"}, "wrong compiled RtMidi API")
    compile_rows = json.loads((BUILD / "compile_commands.json").read_text())
    selected = [r for r in compile_rows if "CMakeFiles/" + TARGET + ".dir/" in r.get("command", "")]
    require(len(selected) == 2, "preset target must compile exactly its unchanged two sources")
    require({Path(r["file"]).resolve() for r in selected} == {
        ROOT / "apps/standalone/native_tests/test_standalone_preset_raster.cpp",
        ROOT / "apps/standalone/InstrumentView.cpp"}, "preset compile source identity changed")
    for row in selected:
        tokens = shlex.split(row["command"])
        require({"-O3", "-DNDEBUG", "-std=c++20", "-Wall", "-Wextra", "-Wpedantic", "-Wconversion",
                 "-Wsign-conversion", "-Wshadow", "-Werror"} <= set(tokens), "normal compiler flags missing")
        require(not any(x.startswith(("-fsanitize", "-fprofile", "-flto")) or x in {"-pg", "-g"} for x in tokens), "instrumented/altered build flags")
    save("configuration.json", {"expected_cache": expected, "actual_cache": cache,
         "compiler": compiler_info, "sdl_macros": macros, "capability": capability,
         "targets": retained, "fixture_compile_commands": selected})


def build() -> None:
    command(["cmake", "--build", str(BUILD), "--config", "Release", "--target", TARGET,
             "--parallel", "2", "--verbose"], "build", timeout=1500)
    command([sys.executable, "tools/acquire_rtmidi.py", "--verify-existing",
        str(Path(os.environ["RUNNER_TEMP"]) / "hammond-rtmidi"), "--prepare-build-copy",
        str(BUILD / "apps/standalone/hammond_rtmidi-prepared")], "rtmidi-prepared-verify", timeout=120)
    verify_configuration()
    require(BINARY.is_file() and not BINARY.is_symlink(), "fixture binary absent")
    (OUT / "binary").mkdir()
    shutil.copy2(BINARY, OUT / "binary" / TARGET)
    binary_uuid = None
    for argv, label in ((["/usr/bin/file", str(BINARY)], "binary-file"),
                        (["/usr/bin/lipo", "-archs", str(BINARY)], "binary-arch"),
                        (["/usr/bin/otool", "-L", str(BINARY)], "binary-modules"),
                        (["/usr/bin/otool", "-l", str(BINARY)], "binary-load-commands"),
                        (["/usr/bin/xcrun", "dwarfdump", "--uuid", str(BINARY)], "binary-uuid")):
        result = command(argv, label)
        if label == "binary-arch":
            require(result.log.read_text().strip() == "x86_64", "wrong binary architecture")
        if label == "binary-uuid":
            matches = re.findall(r"^UUID:\s+([0-9A-Fa-f-]+)\s+\(x86_64\)\s+(.+?)\s*$",
                                 result.log.read_text(), re.M)
            require(len(matches) == 1 and matches[0][1] == str(BINARY),
                    "missing/ambiguous exact-fixture x86_64 Mach-O UUID")
            binary_uuid = normalized_uuid(matches[0][0])
    require(binary_uuid is not None, "fixture UUID was not retained")
    save("binary-identity.json", {"path": str(BINARY), "sha256": digest(BINARY),
         "architecture": "x86_64", "uuid": binary_uuid})
    save("prepared-before.json", prepared_binary_inputs())


def bind_sample_report(association: dict | None, binary_identity: dict) -> dict:
    """Fail closed on absent/ambiguous identity; retain original bytes unchanged."""
    report = OUT / "sample.txt"
    record = {"bound": False, "errors": [], "expected_binary": binary_identity,
              "expected_association": association, "parsed": {}}
    try:
        require(report.is_file() and not report.is_symlink(), "sample report absent or not a regular file")
        raw = report.read_bytes()
        record.update(report_bytes=len(raw), report_sha256=hashlib.sha256(raw).hexdigest())
        text = raw.decode("utf-8")
        require(association is not None, "no retained exact-child association")
        process = re.findall(r"^Process:\s+(.+?)\s+\[(\d+)\]\s*$", text, re.M)
        paths = re.findall(r"^Path:\s+(.+?)\s*$", text, re.M)
        parents = re.findall(r"^Parent Process:\s+(.+?)\s+\[(\d+)\]\s*$", text, re.M)
        sections = list(re.finditer(r"^Binary Images:[ \t]*$", text, re.M))
        record["parsed"].update(process_headers=process, path_headers=paths,
                                parent_headers=parents, binary_image_sections=len(sections))
        require(len(process) == len(paths) == len(parents) == len(sections) == 1,
                "sample identity fields missing or ambiguous")
        images = re.findall(
            r"^[ \t]*0x[0-9A-Fa-f]+[ \t]+-[ \t]+0x[0-9A-Fa-f]+[ \t]+[^\r\n]*?<([0-9A-Fa-f-]+)>[ \t]+([^\r\n]+?)[ \t]*$",
            text[sections[0].end():], re.M)
        fixture_images = [{"uuid": normalized_uuid(uuid), "path": path}
                          for uuid, path in images if path == binary_identity["path"]]
        record["parsed"]["exact_fixture_images"] = fixture_images
        exact_path_lines = [line for line in text[sections[0].end():].splitlines()
                            if re.search(r"[ \t]" + re.escape(binary_identity["path"]) + r"[ \t]*$", line)]
        record["parsed"]["exact_fixture_image_lines"] = exact_path_lines
        require(len(fixture_images) == len(exact_path_lines) == 1,
                "exact fixture Binary Images path missing, malformed or ambiguous")
        parent = association["ctest_parent"]
        checks = {
            "process_pid": int(process[0][1]) == association["fixture"]["pid"],
            "process_name": process[0][0] == Path(binary_identity["path"]).name,
            "process_path": paths[0] == binary_identity["path"] == association["executable"],
            "parent_pid": int(parents[0][1]) == parent["pid"] == association["ctest_pid"],
            "parent_name": parents[0][0] == Path(parent["executable"]).name,
            "fixture_uuid": fixture_images[0]["uuid"] == binary_identity["uuid"],
            "retained_binary_hash": association["executable_sha256"] == binary_identity["sha256"],
        }
        record["checks"] = checks
        require(all(checks.values()), "sample identity mismatch: " + repr([k for k, v in checks.items() if not v]))
        record["bound"] = True
    except Exception:
        record["errors"].append(traceback.format_exc())
    save("sample-identity-binding.json", record)
    return record


def discovery() -> dict:
    result = command(["ctest", "--test-dir", str(BUILD), "-C", "Release", "--show-only=json-v1",
                      "--no-tests=error", "-R", "^" + TARGET + "$"], "discovery")
    shutil.copy2(result.log, OUT / "ctest-discovered.json")
    tests = json.loads(result.log.read_text())["tests"]
    require(len(tests) == 1 and tests[0]["name"] == TARGET, "selection must contain exactly the original fixture")
    case = tests[0]
    properties = {p["name"]: p["value"] for p in case["properties"]}
    require(case["command"] == [str(BINARY)] and case["config"] == "Release", "fixture command identity changed")
    require(set(properties) == {"TIMEOUT", "LABELS", "WORKING_DIRECTORY"}, "unexpected test properties")
    require(properties["TIMEOUT"] == 30 and set(properties["LABELS"]) == {"native", "standalone"}, "original 30-second guard or labels changed")
    require(Path(properties["WORKING_DIRECTORY"]).resolve() == BINARY.parent, "working directory changed")
    return case


def observe() -> None:
    # O_EXCL-like creation is a second local barrier against an accidental repeat.
    with (OUT / "fixture-execution-started.json").open("x") as stream:
        json.dump({"utc": utc(), "planned_executions": 1}, stream)
    source_guard("immediately-before")
    verify_configuration()
    require(json.loads((OUT / "prepared-before.json").read_text()) == prepared_binary_inputs(), "prepared inputs changed before execution")
    binary_identity = json.loads((OUT / "binary-identity.json").read_text())
    require(binary_identity["path"] == str(BINARY) and binary_identity["sha256"] == digest(BINARY),
            "retained fixture binary identity changed")
    case = discovery()
    process_rows("processes-before-ctest")
    before_self = usage(resource.getrusage(resource.RUSAGE_SELF))
    argv = ["ctest", "--test-dir", str(BUILD), "-C", "Release", "-V", "--parallel", "1",
            "--no-tests=error", "-R", "^" + TARGET + "$", "--output-junit", str(OUT / "ctest.xml")]
    save("execution-plan.json", {"argv": argv, "discovered": case,
        "generated_timeout_seconds": 30, "sample_seconds": SAMPLE_SECONDS,
        "sample_interval_ms": SAMPLE_INTERVAL_MS, "sampler_watchdog_seconds": SAMPLER_WATCHDOG_SECONDS,
        "supervisor_watchdog_seconds": SUPERVISOR_WATCHDOG_SECONDS,
        "overhead": "Unknown causal perturbation; recorded observer cost is not an upper bound on target slowdown.",
        "claim": "Profile a new execution of the presently passing unchanged fixture. The successor's 18.0883-second pass and two earlier timeouts remain separate; this cannot reconstruct them, show a timing repair or prove stability."})
    ctest = Owned(argv, "ctest")
    sampler = None
    target = None
    association = None
    target_loss_recorded = False
    errors = []
    scan_due = ctest.start
    resource_due = ctest.start
    association_closed = False
    try:
        require(proc_path(ctest.pid) == str(Path(shutil.which("ctest")).resolve()), "CTest executable PID identity mismatch")
        while ctest.poll() is None:
            now = time.monotonic()
            if now - ctest.start > SUPERVISOR_WATCHDOG_SECONDS:
                errors.append("CTest supervisor watchdog: broken control path, never an accepted fixture timeout")
                ctest.stop("supervisor watchdog; generated fixture guard remains 30", group=True)
                break
            if target is None and not association_closed and now >= scan_due:
                rows = process_rows("association")
                matches = [r for r in rows if r["ppid"] == ctest.pid and r["pgid"] == ctest.pid
                           and proc_path(r["pid"]) == str(BINARY)]
                require(len(matches) <= 1, "ambiguous exact CTest fixture child")
                if matches:
                    target = matches[0]
                    parents = [r for r in rows if r["pid"] == ctest.pid and
                               r["ppid"] == os.getpid() and r["pgid"] == ctest.pid]
                    require(len(parents) == 1, "missing exact owned CTest parent identity")
                    parent = parents[0]
                    parent_executable = proc_path(ctest.pid)
                    require(parent_executable == str(Path(shutil.which("ctest")).resolve()),
                            "CTest parent executable changed")
                    require(os.getsid(target["pid"]) == ctest.pid and ctest.poll() is None,
                            "fixture left the owned CTest session")
                    # Immediate second parent/start/path observation before the
                    # only attachment; no broad name matching or -wait option.
                    confirmation = process_rows("association-confirm")
                    require(target in confirmation and parent in confirmation and
                            proc_path(target["pid"]) == str(BINARY) and
                            proc_path(ctest.pid) == parent_executable, "fixture/parent identity changed before attachment")
                    association = {"ctest_pid": ctest.pid, "fixture": target,
                         "ctest_parent": dict(parent, executable=parent_executable),
                         "executable": str(BINARY), "executable_sha256": digest(BINARY), "utc": utc(),
                         "limitation": "External PID lookup/attachment is not atomic; report identity is additionally checked, without a race-free attachment claim."}
                    save("target-association.json", association)
                    sampler = Owned([SAMPLE, str(target["pid"]), str(SAMPLE_SECONDS),
                        str(SAMPLE_INTERVAL_MS), "-mayDie", "-file", str(OUT / "sample.txt")], "sample-target")
                scan_due = now + 0.1
                if target is None and now - ctest.start >= ASSOCIATION_SECONDS:
                    errors.append("No exact fixture child found inside the 3-second association window")
                    association_closed = True
            if target is not None and now >= resource_due:
                rows = process_rows("process-identity")
                alive = target in rows and proc_path(target["pid"]) == str(BINARY)
                sampler_active = sampler is not None and sampler.poll() is None
                record = {"utc": utc(), "seconds_since_ctest_start": now - ctest.start,
                          "exact_identity_still_present": alive, "sampler_process_active": sampler_active,
                          "load_average": os.getloadavg()}
                if not alive and sampler_active:
                    record["classification"] = "target_identity_lost_while_sampler_process_active"
                    if not target_loss_recorded:
                        errors.append("exact target identity lost while sampler process was active; this conservatively includes symbolization/reporting, not proof that the five-second sampling interval failed")
                        target_loss_recorded = True
                if alive:
                    ps = command(["/bin/ps", "-p", str(target["pid"]), "-o", RESOURCE_FIELDS],
                        "target-resources", timeout=1, check=False)
                    record["resource_command_record"] = ps.prefix + ".json"
                    record["resource_exit_code"] = ps.process.returncode
                    if ps.process.returncode != 0 and proc_path(target["pid"]) == str(BINARY):
                        errors.append("target resource collection failed while fixture was still present")
                append("resource-observations.jsonl", record)
                resource_due = now + 1
            if sampler is not None and sampler.poll() is None and now - sampler.start > SAMPLER_WATCHDOG_SECONDS:
                errors.append("sampler exceeded its independent 12-second wall watchdog")
                sampler.stop("sampler watchdog")
            time.sleep(0.05)
    except BaseException:
        errors.append(traceback.format_exc())
        # An observation failure does not truncate a normally controlled fixture.
        # Let original CTest finish under its own 30-second guard, bounded only by
        # the separately classified broken-supervisor failsafe.
        while ctest.poll() is None and time.monotonic() - ctest.start <= SUPERVISOR_WATCHDOG_SECONDS:
            if sampler is not None and sampler.poll() is None and time.monotonic() - sampler.start > SAMPLER_WATCHDOG_SECONDS:
                sampler.stop("sampler watchdog after observation error")
            time.sleep(0.05)
        if ctest.poll() is None:
            ctest.stop("supervisor watchdog after observation error", group=True)
    finally:
        if sampler is not None:
            # CTest can finish between periodic observations. Check once more
            # before waiting for a still-running sampler's reporting/cleanup.
            if sampler.poll() is None and target is not None:
                try:
                    rows = process_rows("identity-at-ctest-exit")
                    alive = target in rows and proc_path(target["pid"]) == str(BINARY)
                    active = sampler.poll() is None
                    append("resource-observations.jsonl", {"utc": utc(),
                        "phase": "ctest_finished_or_observation_exception",
                        "exact_identity_still_present": alive, "sampler_process_active": active,
                        "classification": "target_identity_lost_while_sampler_process_active" if not alive and active else "identity_observation"})
                    if not alive and active and not target_loss_recorded:
                        errors.append("exact target identity lost while sampler process was active at final observation; reporting phase is included, so this does not establish a failed five-second sample")
                        target_loss_recorded = True
                except Exception:
                    errors.append("final active-target identity observation failed: " + traceback.format_exc())
            while sampler.poll() is None and time.monotonic() - sampler.start <= SAMPLER_WATCHDOG_SECONDS:
                time.sleep(0.05)
            if sampler.poll() is None:
                errors.append("sampler cleanup watchdog")
                sampler.stop("final sampler watchdog")
            if sampler.process.returncode != 0:
                errors.append("sample returned " + str(sampler.process.returncode))
        else:
            errors.append("no target sample was executed")
        if not (OUT / "sample.txt").is_file() or (OUT / "sample.txt").stat().st_size == 0:
            errors.append("sampling report missing or empty")
        binding = bind_sample_report(association, binary_identity)
        if not binding["bound"]:
            errors.append("sample report is not bound to the selected fixture, CTest parent and retained Mach-O UUID; see sample-identity-binding.json")
        shutil.copy2(ctest.log, OUT / "ctest.log")
        log = ctest.log.read_text(errors="replace")
        if not re.search(r"Test timeout computed to be: 30(?:\.0+)?\s", log):
            errors.append("actual CTest output did not confirm its computed 30-second guard")
        result = {"ctest": ctest.record, "sampler": sampler.record if sampler else None,
                  "monitor_self_before": before_self,
                  "monitor_self_after": usage(resource.getrusage(resource.RUSAGE_SELF)),
                  "sample_identity_binding": binding,
                  "target_identity_loss_while_sampler_active": target_loss_recorded,
                  "errors": errors, "execution_count": 1, "acceptance_claim": False,
                  "resource_scope": "wait4 is the OS-supplied CTest child/subtree record, not isolated fixture CPU; ps snapshots identify the fixture while present."}
        try:
            xml = ET.parse(OUT / "ctest.xml").getroot()
            cases = xml.findall(".//testcase")
            require(len(cases) == 1 and cases[0].get("name") == TARGET, "wrong/missing JUnit testcase")
            result["junit"] = {"suite": xml.attrib, "testcase": cases[0].attrib,
                              "failure": [dict(x.attrib) for x in cases[0].findall("failure")],
                              "system_out": cases[0].findtext("system-out", default="")}
            if ctest.process.returncode == 0:
                expected = "192 preserved label/focus cases, 160 full-size accidental glyph cases, 752 other-manual/accidental isolation cases, 96 applied/pending/Cancel/rejection checks; failures=0"
                require(expected in log, "successful fixture did not report all unchanged counters")
        except Exception:
            errors.append(traceback.format_exc())
        save("observation.json", result)
    require(ctest.process.returncode == 0, "original CTest failure preserved: " + str(ctest.process.returncode))
    require(not errors, "diagnostic failed independently; inspect observation.json")


def finalize() -> None:
    errors = []
    for label, operation in (
        ("source-after", lambda: source_guard("final")),
        ("sdl-final", lambda: command([sys.executable, "tools/acquire_sdl2.py", "--verify-existing",
            str(Path(os.environ["RUNNER_TEMP"]) / "hammond-sdl2")], "sdl-final", timeout=120)),
        ("rtmidi-final", lambda: command([sys.executable, "tools/acquire_rtmidi.py", "--verify-existing",
            str(Path(os.environ["RUNNER_TEMP"]) / "hammond-rtmidi"), "--prepare-build-copy",
            str(BUILD / "apps/standalone/hammond_rtmidi-prepared")], "rtmidi-final", timeout=120))):
        try:
            operation()
        except Exception:
            errors.append({"operation": label, "error": traceback.format_exc()})
    if (OUT / "prepared-before.json").exists():
        after = prepared_binary_inputs()
        save("prepared-after.json", after)
        if json.loads((OUT / "prepared-before.json").read_text()) != after:
            errors.append({"operation": "prepared-inputs", "error": "binary/object/generated inputs changed"})
    for name in ("LastTest.log", "LastTestsFailed.log"):
        path = BUILD / "Testing/Temporary" / name
        if path.exists():
            shutil.copy2(path, OUT / name)
    for path in (ROOT / "data/dependencies/sdl2-lock.json", ROOT / "data/dependencies/rtmidi-lock.json"):
        shutil.copy2(path, OUT / path.name)
    save("finalization.json", {"utc": utc(), "errors": errors,
         "investigation_only": True, "main_or_session_gate_closed": False})
    require(not errors, "finalization retained failures; see finalization.json")


def seal_inventory() -> None:
    files = {str(p.relative_to(OUT)): {"bytes": p.stat().st_size, "sha256": digest(p)}
             for p in sorted(OUT.rglob("*")) if p.is_file() and p.name != "artifact-inventory.json"}
    save("artifact-inventory.json", files)


def main() -> int:
    global STAGE
    require(len(sys.argv) == 2 and sys.argv[1] in
            {"prepare", "acquire", "configure", "build", "observe", "finalize"}, "invalid stage")
    STAGE = sys.argv[1]
    os.chdir(ROOT)
    require(not OUT.is_symlink(), "evidence directory cannot be a symlink")
    OUT.mkdir(exist_ok=True)
    started = utc()
    try:
        globals()[STAGE]()
    except BaseException:
        error = traceback.format_exc()
        save("stage-" + STAGE + ".json", {"started_utc": started, "ended_utc": utc(), "exit_code": 2, "error": error})
        if STAGE == "finalize":
            seal_inventory()
        print(error, file=sys.stderr, flush=True)
        return 2
    save("stage-" + STAGE + ".json", {"started_utc": started, "ended_utc": utc(), "exit_code": 0})
    if STAGE == "finalize":
        seal_inventory()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
