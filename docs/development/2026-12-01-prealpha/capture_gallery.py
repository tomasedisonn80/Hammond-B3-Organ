#!/usr/bin/env python3
"""Capture the original nine browser journeys once against frozen final sources.

Run only after root has coherently built and frozen the supplied executable.
This does not build, retry, clean up, qualify hardware, or establish visual 1:1.
Both output directories must be absent. All original evidence stays read-only.

Example, from the repository root:
  python3 -B docs/development/2026-12-01-prealpha/capture_gallery.py \
    --repo . --executable ../build-native/apps/standalone/hammond_standalone \
    --baseline ../evidence/pre-browser/hammond_standalone \
    --evidence ../evidence/browser-final-gallery

Pillow is needed solely for lossless BMP-to-RGB-PNG conversion and comparison.
The exact fixed inputs and replay bytes come from the preserved original gallery,
with their identities checked against its A042 audit; no test module is imported.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import platform
import stat
import subprocess
import sys
import time
import traceback

from PIL import Image, ImageChops, __version__ as PILLOW_VERSION


SESSION = Path("docs/development/2026-12-01-prealpha")
DURATION_MS = 2200
PROCESS_TIMEOUT = 9.0
WIDE_NAME = "W" * 48
# Order, dimensions, skins and journeys are unchanged from browser-gallery/capture.py.
JOURNEYS = (
    ("browser-reference", (1672, 941), False, False),
    ("browser-minimum-wide", (960, 700), False, False),
    ("browser-reference-wide", (1672, 941), False, False),
    ("browser-minimum-flat-wide", (960, 700), True, False),
    ("browser-reference-flat", (1672, 941), True, False),
    ("closed-before-reference", (1672, 941), False, True),
    ("closed-after-reference", (1672, 941), False, False),
    ("closed-before-minimum-flat", (960, 700), True, True),
    ("closed-after-minimum-flat", (960, 700), True, False),
)
FIXED_INPUTS = (
    Path("controls.b3controls"), Path("registrations/Sunday warm.b3registration"),
    Path("registrations") / (WIDE_NAME + ".b3performance"),
)
REQUIRED_GENERATED = ("EmbeddedProfile.h", "ReferenceArtData.h", "ReferenceApronData.h")
# Generation inputs supporting the actual core/standalone binary, in addition to
# every production C++/header, CMake module and the 21 A042 asset paths.
RUNTIME_INPUTS = (
    "data/profiles/nominal-unmeasured-v1.json", "data/profile.schema.json",
    "data/pedal-map.json", "data/references/factory-table-iii.json",
    "data/references/review-a-pedal.csv", "data/references/review-b-pedal.csv",
    "data/scanner/atlas-late-b3-nominal-v1.json", "data/scanner-line.schema.json",
    "data/registrations/atlas-chapel-nominal-v1.json",
    "data/registrations/review-a-chapel.csv", "data/registrations/review-b-chapel.csv",
    "data/chapel-presets.schema.json", "data/dependencies/sdl2-lock.json",
    "data/dependencies/rtmidi-lock.json", "data/dependencies/vst3-sdk-lock.json",
    "tools/compile_profile.py", "tools/embed_profile.py", "tools/compile_pedal_routing.py",
    "tools/validate_pedal_map.py", "tools/validate_factory_reference.py",
    "tools/compile_scanner_line.py", "tools/compile_chapel_presets.py",
    "tools/compile_fixed_registrations.py", "tools/acquire_sdl2.py",
)


def require(condition, message):
    # Remains active even if the helper is invoked with python -O.
    if not condition:
        raise RuntimeError(message)


def utc_now():
    return datetime.now(timezone.utc).isoformat()


def sha(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def identity(path):
    return {"path": str(path), "bytes": path.stat().st_size, "sha256": sha(path)}


def identities(paths, root):
    return {str(path.relative_to(root)): identity(path) for path in sorted(set(paths))}


def all_files(root):
    require(root.is_dir(), f"Required original directory is missing: {root}")
    return sorted(path for path in root.rglob("*") if path.is_file())


def new_bytes(path, content):
    with path.open("xb") as stream:
        stream.write(content)


def json_bytes(value):
    return (json.dumps(value, indent=2, sort_keys=True, ensure_ascii=True, allow_nan=False) + "\n").encode("utf-8")


def read_cache(path):
    result = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line and not line.startswith(("#", "//")) and ":" in line and "=" in line:
            name_type, value = line.split("=", 1)
            result[name_type.split(":", 1)[0]] = value
    return result


def repository_sources(repo):
    return [path for base in ("src", "include", "apps/standalone")
            for path in (repo / base).rglob("*")
            if path.suffix in (".cpp", ".cc", ".cxx", ".h", ".hpp", ".inl")
            and not any(part == "tests" or part.endswith("_tests") for part in path.parts)]


def build_files(build):
    paths = [build / "CMakeCache.txt", build / "compile_commands.json", build / "nominal.b3p",
             build / "generated/standalone-capabilities.json", build / "_sdl2/libSDL2.a",
             build / "libhammond_core.a"]
    paths += list((build / "CMakeFiles").glob("*/CMake*Compiler.cmake"))
    paths += list((build / "_sdl2").glob("include*/**/SDL_config.h"))
    for target in ("hammond_standalone", "hammond_standalone_audio", "hammond_standalone_replay",
                   "hammond_standalone_drawing", "hammond_standalone_support"):
        directory = build / "apps/standalone/CMakeFiles" / (target + ".dir")
        paths += [directory / "link.txt", directory / "flags.make"]
        if target != "hammond_standalone":
            paths.append(build / "apps/standalone" / ("lib" + target + ".a"))
    return paths


def snapshot(repo, build, executable, baseline, original, original_gallery, assets, sdl_root):
    cmake = [repo / "CMakeLists.txt", repo / "apps/standalone/CMakeLists.txt"]
    cmake += list((repo / "cmake").rglob("*.cmake"))
    generated = list((build / "generated").rglob("*.h"))
    generated += [build / "apps/standalone/generated" / name for name in REQUIRED_GENERATED]
    return {
        "production_cpp_headers": identities(repository_sources(repo), repo),
        "cmake": identities(cmake, repo),
        "repository_assets_a042": identities([repo / name for name in assets], repo),
        "runtime_profile_and_generation_inputs": identities([repo / name for name in RUNTIME_INPUTS], repo),
        "generated_headers": identities(generated, build),
        "build_configuration_and_link_inputs": identities(build_files(build), build),
        "current_executable": identity(executable),
        "baseline_executable": identity(baseline),
        "baseline_provenance": identity(baseline.parent / "provenance.json"),
        "capture_helper": identity(Path(__file__).resolve()),
        "original_evidence": identities(all_files(original), original),
        "original_gallery": identities(all_files(original_gallery), original_gallery),
        "sdl_identity_files": identities([sdl_root / name for name in (
            "CMakeLists.txt", "include/SDL.h", "include/SDL_version.h", "LICENSE.txt")], sdl_root),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[3])
    parser.add_argument("--executable", type=Path, help="Coherently built Release standalone, MIDI OFF")
    parser.add_argument("--baseline", type=Path, help="Preserved pre-browser executable; provenance.json beside it")
    parser.add_argument("--evidence", type=Path, help="New raw output directory; must not exist")
    parser.add_argument("--build-dir", type=Path, help="Build metadata location; defaults beside the repository")
    parser.add_argument("--original-evidence", type=Path, help="Read-only original browser-gallery inputs")
    args = parser.parse_args()
    repo = args.repo.resolve(strict=True)
    build = (args.build_dir or repo.parent / "build-native").resolve(strict=True)
    executable = (args.executable or build / "apps/standalone/hammond_standalone").resolve(strict=True)
    baseline = (args.baseline or repo.parent / "evidence/pre-browser/hammond_standalone").resolve(strict=True)
    original = (args.original_evidence or repo.parent / "evidence/browser-gallery").resolve(strict=True)
    original_gallery = repo / SESSION / "gallery"
    evidence_arg = args.evidence or repo.parent / "evidence/browser-final-gallery"
    # Check lexists before resolving so a dangling output symlink is also refused.
    gallery = repo / SESSION / "gallery-final"
    require(not os.path.lexists(evidence_arg), f"Refusing existing evidence output: {evidence_arg}")
    require(not os.path.lexists(gallery), f"Refusing existing gallery output: {gallery}")
    evidence = evidence_arg.resolve()
    for protected in (original, original_gallery, baseline.parent, build):
        require(not evidence.is_relative_to(protected), f"Output would enter preserved inputs: {protected}")
    require(not evidence.is_relative_to(gallery) and not gallery.is_relative_to(evidence),
            "Evidence and gallery output directories must be disjoint")
    require(os.access(executable, os.X_OK) and os.access(baseline, os.X_OK), "Both binaries must be executable")
    evidence.mkdir(parents=True, exist_ok=False)
    gallery.mkdir(exist_ok=False)
    started = time.monotonic()
    manifest = {
        "schema_version": 1, "kind": "Actual final-source standalone software captures",
        "state": "in_progress", "started_utc": utc_now(),
        "helper_command": list(getattr(sys, "orig_argv", [sys.executable, *sys.argv])),
        "helper_cwd": str(Path.cwd()), "repo": str(repo), "build_dir": str(build),
        "evidence_dir": str(evidence), "gallery_dir": str(gallery),
        "duration_ms": DURATION_MS, "application_timeout_seconds": PROCESS_TIMEOUT,
        "python": sys.version, "pillow": PILLOW_VERSION, "platform": platform.platform(),
        "decoded_pixel_convention": "RGB unsigned 8-bit, tightly packed row-major R,G,B; no headers/alpha",
        "records": [], "closed_comparisons": [], "processes": [],
        "limitations": [
            "Actual SDL dummy audio/video and software renderer; no native-display, DPI, hardware or DAW qualification",
            "Five Applied browser poses and two closed pairs; no complete default-size/outcome-gallery claim",
            "The utility modal has no physical B-3 counterpart; header name/arrows remain deferred",
            "Nominal dry instrument; whole-interface 1:1 remains unmet and unwaived",
            "Preserved baseline contains earlier model/modal foundations, predating browser integration; it is not a pristine original-base build",
            "Before/after source identities bind this capture interval, not an independent binary rebuild or hosted CI result",
        ],
    }
    progress_path = evidence / "manifest.partial.json"

    def progress():
        # Only this new run's checkpoint is updated; final and original manifests are never overwritten.
        progress_path.write_bytes(json_bytes(manifest))

    def run_process(label, command, cwd, environment, delta, timeout):
        stdout, stderr = evidence / (label + ".stdout"), evidence / (label + ".stderr")
        record = {"label": label, "command": [str(value) for value in command], "cwd": str(cwd),
                  "environment_delta": delta, "timeout_seconds": timeout,
                  "started_utc": utc_now(), "exit_code": None, "timed_out": False}
        manifest["processes"].append(record)
        progress()
        process = None
        process_started = time.monotonic()
        try:
            with stdout.open("xb") as out, stderr.open("xb") as err:
                process = subprocess.Popen(record["command"], cwd=cwd, env=environment,
                                           stdin=subprocess.DEVNULL, stdout=out, stderr=err)
                record["pid"] = process.pid
                try:
                    record["exit_code"] = process.wait(timeout=timeout)
                except subprocess.TimeoutExpired:
                    record["timed_out"] = True
                    process.kill()
                    record["exit_code"] = process.wait(timeout=2)
                    raise
        except BaseException as error:
            record["exception"] = {"type": type(error).__name__, "message": str(error)}
            if process is not None and process.poll() is None:
                process.kill()
                record["exit_code"] = process.wait(timeout=2)
            raise
        finally:
            record.update(finished_utc=utc_now(), elapsed_seconds=time.monotonic() - process_started)
            record["stdout"] = identity(stdout) if stdout.exists() else None
            record["stderr"] = identity(stderr) if stderr.exists() else None
            progress()
        return record

    git_env = dict(os.environ)
    git_unset = [key for key in ("GIT_DIR", "GIT_COMMON_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE",
                 "GIT_OBJECT_DIRECTORY", "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_NAMESPACE", "GIT_PREFIX")
                 if key in git_env]
    for key in git_unset:
        del git_env[key]
    git_set = {"GIT_OPTIONAL_LOCKS": "0", "GIT_NO_REPLACE_OBJECTS": "1",
               "GIT_NO_LAZY_FETCH": "1", "GIT_TERMINAL_PROMPT": "0"}
    git_env.update(git_set)

    def git_observation(label, directory):
        result = {}
        for suffix, options in (("revision", ["rev-parse", "HEAD", "HEAD^{tree}"]),
                                ("status", ["status", "--porcelain=v1", "--untracked-files=all"])):
            command = ["git", "-c", "core.fsmonitor=false", "-c", "protocol.allow=never", *options]
            item = run_process(label + "-" + suffix, command, directory, git_env,
                               {"set": git_set, "unset": git_unset}, 30)
            require(item["exit_code"] == 0, f"Git identity observation failed: {label}-{suffix}")
            result[suffix] = Path(item["stdout"]["path"]).read_text(encoding="utf-8")
        return result

    assets = None
    sdl_root = None
    frozen = None
    progress()
    try:
        audit_path = original / "a042-metadata-audit.json"
        audit = json.loads(audit_path.read_bytes())
        previous = json.loads((original_gallery / "manifest.json").read_bytes())
        require(previous["post_capture_metadata_audit"]["audit_sha256"] == sha(audit_path), "Original audit binding changed")
        require(sha(original / "capture.py") == next(iter(audit["capture_script_sha256"].values())),
                "Original capture helper differs from the A042 audit")
        previous_records = {record["name"]: record for record in previous["records"]}
        require(set(previous_records) == {journey[0] for journey in JOURNEYS}, "Original nine-record set changed")
        assets = sorted(audit["repository_asset_sha256"])
        require(len(assets) == 21, "Expected the 21 explicitly audited repository asset paths")
        cache = read_cache(build / "CMakeCache.txt")
        require(cache["CMAKE_BUILD_TYPE"] == "Release", "Capture requires the Release configuration")
        require(cache["HAMMOND_ENABLE_MIDI"] == "OFF", "Capture requires actual MIDI OFF build metadata")
        require(cache["HAMMOND_BUILD_STANDALONE"] == "ON", "Standalone is not enabled in this build")
        require(cache["SDL_STATIC"] == "ON" and cache["SDL_SHARED"] == "OFF", "Expected pinned static SDL2")
        require(Path(cache["CMAKE_HOME_DIRECTORY"]).resolve() == repo, "Build metadata names another repository")
        sdl_root = Path(cache["HAMMOND_SDL2_ROOT"]).resolve(strict=True)
        lock = json.loads((repo / "data/dependencies/sdl2-lock.json").read_bytes())
        capabilities = json.loads((build / "generated/standalone-capabilities.json").read_bytes())
        require(capabilities["midi"]["enabled"] is False, "Generated capabilities do not confirm MIDI OFF")
        require(capabilities["sdl2"]["commit"] == lock["commit"], "Generated SDL pin differs from lock")
        manifest["configuration"] = {
            "applies_to": "Current candidate; baseline has its own retained provenance and actual runtime diagnostics",
            "cache": cache, "capabilities": capabilities, "sdl2_lock": lock,
            "dependency_scope": {"SDL2": "Verified static standalone dependency",
                "RtMidi": "Lock recorded; MIDI backend disabled in this binary",
                "VST3 SDK": "Lock recorded; module and host qualification are outside these standalone captures"},
        }
        manifest["source_before_git"] = git_observation("source-before", repo)
        manifest["source_identity_note"] = "Git HEAD/tree are checkout anchors; the actual worktree file hashes below identify captured production inputs."
        manifest["original_gallery"] = {"manifest": identity(original_gallery / "manifest.json"),
            "a042_audit": identity(audit_path), "capture_helper": identity(original / "capture.py"),
            "original_checkout_anchor": previous["base_commit"],
            "metadata_timing": "Original A042 metadata remains a post-capture audit; this run records its own inputs before launch."}
        baseline_provenance = json.loads((baseline.parent / "provenance.json").read_bytes())
        require(sha(baseline) == baseline_provenance["binary_sha256"], "Preserved baseline/provenance binary mismatch")
        manifest["baseline"] = {"stage": "Earlier model/modal foundations, before browser integration; not pristine original base",
            "executable": identity(baseline), "provenance": identity(baseline.parent / "provenance.json"),
            "original_provenance": baseline_provenance}
        new_bytes(evidence / "baseline-provenance.json", (baseline.parent / "provenance.json").read_bytes())
        helper_copy = evidence / "capture_gallery.py"
        new_bytes(helper_copy, Path(__file__).read_bytes())
        candidate = evidence / "hammond_standalone-candidate"
        new_bytes(candidate, executable.read_bytes())
        candidate.chmod(stat.S_IMODE(executable.stat().st_mode))
        require(sha(candidate) == sha(executable), "Candidate changed during executable copy")
        manifest["candidate_copy"] = identity(candidate)
        manifest["capture_helper_copy"] = identity(helper_copy)
        (evidence / "registrations").mkdir()
        fixed_pins = {Path(name).name: digest for name, digest in audit["fixed_input_sha256"].items()}
        for relative in FIXED_INPUTS:
            require(sha(original / relative) == fixed_pins[relative.name], f"Original fixed input changed: {relative}")
            new_bytes(evidence / relative, (original / relative).read_bytes())
        fixed_paths = [evidence / name for name in FIXED_INPUTS]
        manifest["fixed_inputs_before"] = identities(fixed_paths, evidence)
        script_pins = {Path(name).name: digest for name, digest in audit["script_sha256"].items()}
        manifest["scripts"] = {}
        for name, _, _, _ in JOURNEYS:
            relative = name + ".b3ui"
            source = (original / relative).read_bytes()
            require(hashlib.sha256(source).hexdigest() == script_pins[relative], f"Original replay changed: {relative}")
            require(source.startswith(b"B3UIREPLAY1\nduration_ms 2200\n"), f"Replay guard changed: {relative}")
            script = evidence / relative
            new_bytes(script, source)
            manifest["scripts"][name] = {**identity(script), "ascii_bytes": source.decode("ascii")}
        frozen = snapshot(repo, build, executable, baseline, original, original_gallery, assets, sdl_root)
        manifest["inputs_before"] = frozen
        manifest["inputs_before_recorded_utc"] = utc_now()
        verify_command = [sys.executable, str(repo / "tools/acquire_sdl2.py"), "--verify-existing",
                          str(sdl_root), "--lock", str(repo / "data/dependencies/sdl2-lock.json")]
        verification = run_process("sdl-before", verify_command, repo, os.environ.copy(), {"set": {}, "unset": []}, 45)
        require(verification["exit_code"] == 0, "Pinned SDL verification failed before capture")
        manifest["sdl_before"] = json.loads(Path(verification["stdout"]["path"]).read_bytes())
        profile = json.loads((repo / "data/profiles/nominal-unmeasured-v1.json").read_bytes())
        profile_hash = hashlib.sha256(json.dumps(profile, sort_keys=True, separators=(",", ":"),
                                                ensure_ascii=False, allow_nan=False).encode("utf-8")).hexdigest()
        env_delta = {"set": {"SDL_AUDIODRIVER": "dummy", "SDL_VIDEODRIVER": "dummy"}, "unset": []}
        environment = dict(os.environ, **env_delta["set"])
        manifest["application_environment"] = {
            "delta": env_delta,
            "overridden_previous_values": {key: os.environ.get(key) for key in env_delta["set"]},
            "inherited_environment_sha256": hashlib.sha256(json_bytes(dict(sorted(os.environ.items())))).hexdigest(),
            "relevant_inherited_values": {key: value for key, value in os.environ.items()
                if key.startswith(("SDL_", "LC_")) or key in ("LANG", "LD_LIBRARY_PATH", "LD_PRELOAD")},
        }
        progress()
        images = {}
        for name, size, flat, old in JOURNEYS:
            binary = baseline if old else candidate
            script, diagnostic, bmp = [evidence / (name + suffix) for suffix in (".b3ui", ".json", ".bmp")]
            png = gallery / (name + ".png")
            command = [str(binary), "--state", str(evidence / "controls.b3controls"), "--input-script", str(script),
                       "--diagnostics", str(diagnostic), "--screenshot", str(bmp),
                       "--width", str(size[0]), "--height", str(size[1])]
            if not old:
                command += ["--library", str(evidence / "registrations")]
            if flat:
                command += ["--flat"]
            record = {"name": name, "state": "in_progress", "baseline": old, "dimensions": list(size),
                      "skin": "flat" if flat else "dimensional", "executable_before": identity(binary),
                      "script_before": identity(script), "fixed_inputs_before": identities(fixed_paths, evidence)}
            manifest["records"].append(record)
            progress()
            try:
                process = run_process(name, command, evidence, environment, env_delta, PROCESS_TIMEOUT)
                record["process"] = process
                require(process["exit_code"] == 0, f"{name}: application failed")
                require(process["stdout"]["bytes"] == process["stderr"]["bytes"] == 0, f"{name}: nonempty application output")
                data = json.loads(diagnostic.read_bytes())
                record.update(status=data["status"], runtime=data["runtime"], audio=data["audio"], profile=data["profile"],
                              presentation=data["presentation"]["screenshot"], controls=data["controls"])
                record["replay"] = {key: value for key, value in data["replay"].items() if not isinstance(value, (dict, list))}
                if not old:
                    record["library_before_shutdown"] = data["library"]["before_shutdown"]
                with Image.open(bmp) as decoded:
                    bmp_mode = decoded.mode
                    alpha_range = decoded.getchannel("A").getextrema() if bmp_mode == "RGBA" else None
                    require(bmp_mode == "RGB" or (bmp_mode == "RGBA" and alpha_range == (255, 255)),
                            f"{name}: BMP is not RGB or fully opaque RGBA; refusing a lossy conversion")
                    image = decoded.convert("RGB")
                require(image.size == size, f"{name}: unexpected captured dimensions")
                with png.open("xb") as output:
                    image.save(output, format="PNG")
                with Image.open(png) as encoded:
                    require(encoded.mode == "RGB" and encoded.tobytes() == image.tobytes(), f"{name}: BMP/PNG pixels differ")
                record["pixels"] = {"bmp_mode": bmp_mode, "bmp_alpha_extrema": alpha_range,
                    "png_mode": "RGB", "decoded_mode": "RGB",
                    "dimensions": list(size), "decoded_rgb_bytes": len(image.tobytes()),
                    "decoded_rgb_sha256": hashlib.sha256(image.tobytes()).hexdigest(), "bmp_png_rgb_equal": True}
                progress()
                require(data["runtime"]["video_driver"] == "dummy" and data["runtime"]["renderer"] == "software"
                        and data["audio"]["driver"] == "dummy", f"{name}: actual backend differs")
                require(data["runtime"]["sdl_version"] == lock["version"], f"{name}: actual SDL version differs")
                require(data["midi"]["backend_available"] is False and data["midi"]["backend"] == "unavailable"
                        and data["midi"]["source"] == "none", f"{name}: actual MIDI OFF not observed")
                require(data["errors"]["count"] == 0 and data["runtime"]["screenshot_written"] is True,
                        f"{name}: application error or absent screenshot")
                replay = data["replay"]
                require(all(replay[key] is True for key in ("passed", "completed", "delivered", "final_acknowledged"))
                        and replay["duration_ms"] == DURATION_MS, f"{name}: incomplete replay or changed duration")
                event_count = len(script.read_bytes().splitlines()) - 2
                require(replay["scheduled_events"] == replay["pushed_events"] == event_count, f"{name}: replay event count differs")
                presentation = data["presentation"]
                require(presentation["screenshot"] == presentation["last_painted"] == presentation["before_shutdown"],
                        f"{name}: screenshot and final painted observations differ")
                require(record["presentation"]["presentation"] == record["skin"]
                        and record["presentation"]["workspace"] == "play", f"{name}: unexpected presentation")
                require(data["profile"] == {"id": profile["profile_id"], "authoring_sha256": profile_hash},
                        f"{name}: actual embedded profile differs")
                require(json_bytes(data["controls"]) == json_bytes(previous_records[name]["controls"]),
                        f"{name}: controls differ from the preserved same-journey state")
                if name.startswith("browser-"):
                    view = data["library"]["before_shutdown"]
                    wide = name.endswith("-wide")
                    target = WIDE_NAME if wide else "Sunday warm"
                    require(view["open"] is True and view["operation"]["outcome"] == "applied"
                            and view["current"]["origin"] == "recall", f"{name}: recall not applied")
                    require(view["current"]["name"] == view["operation"]["target_name"] == view["selected_preview"]["name"] == target,
                            f"{name}: Current, Applied or preview target differs")
                    require(view["name_draft"] == (WIDE_NAME if wide else "")
                            and view["name_caret"] == (48 if wide else 0), f"{name}: name/caret differs")
                    require(view["focus"] == ("name" if wide else "recall") and view["save_scope"] == "Registration"
                            and view["save_effects"] == 0, f"{name}: focus, independent scope or effects differ")
                    require(view["desired_controls"] == view["actual_controls"] == data["controls"], f"{name}: controls not acknowledged")
                    require(record["presentation"]["overlay"] == "registration", f"{name}: browser not captured")
                else:
                    require(record["presentation"]["overlay"] == "none" and data["status"] == "Loaded saved controls.",
                            f"{name}: closed common-Load pose differs")
                    if not old:
                        require(data["library"]["before_shutdown"]["open"] is False, f"{name}: browser still open")
                images[name] = image
                record["state"] = "captured_pending_input_stability"
            except BaseException:
                record["state"] = "failed"
                raise
            finally:
                payloads = [script, diagnostic, bmp, evidence / (name + ".stdout"), evidence / (name + ".stderr"), png]
                record["payloads"] = {path.name: identity(path) if path.exists() else None for path in payloads}
                record["executable_after"] = identity(binary)
                record["fixed_inputs_after"] = identities(fixed_paths, evidence)
                record["script_after"] = identity(script)
                progress()
            require(record["executable_before"] == record["executable_after"]
                    and record["script_before"] == record["script_after"]
                    and record["fixed_inputs_after"] == manifest["fixed_inputs_before"], f"{name}: capture inputs changed")
            require(set(path.name for path in (evidence / "registrations").iterdir()) == {path.name for path in FIXED_INPUTS[1:]},
                    f"{name}: unexpected library filesystem effect")
            record["state"] = "passed"
            progress()
            print(f"{name}: actual replay and lossless capture passed", flush=True)
            if name.startswith("closed-after-"):
                pair = name.removeprefix("closed-after-")
                before_name = "closed-before-" + pair
                old_image = images[before_name]
                changed = sum(a != b for a, b in zip(old_image.getdata(), image.getdata()))
                comparison = {"name": pair, "before": before_name, "after": name, "dimensions": list(size),
                    "pixels": size[0] * size[1], "changed_pixels": changed,
                    "bounding_box": ImageChops.difference(old_image, image).getbbox(),
                    "decoded_rgb_equal": old_image.tobytes() == image.tobytes(),
                    "complete_png_bytes_equal": (gallery / (before_name + ".png")).read_bytes() == png.read_bytes()}
                manifest["closed_comparisons"].append(comparison)
                progress()
                require(changed == 0 and comparison["bounding_box"] is None and comparison["decoded_rgb_equal"]
                        and comparison["complete_png_bytes_equal"], f"Closed {pair}: complete RGB/PNG equality failed")
                print(f"Closed {pair}: zero changed pixels and equal complete PNG bytes", flush=True)
        manifest["source_after_git"] = git_observation("source-after", repo)
        verification = run_process("sdl-after", verify_command, repo, os.environ.copy(), {"set": {}, "unset": []}, 45)
        require(verification["exit_code"] == 0, "Pinned SDL verification failed after capture")
        manifest["sdl_after"] = json.loads(Path(verification["stdout"]["path"]).read_bytes())
        manifest["inputs_after"] = snapshot(repo, build, executable, baseline, original, original_gallery, assets, sdl_root)
        manifest["inputs_after_recorded_utc"] = utc_now()
        manifest["source_stable"] = frozen == manifest["inputs_after"]
        progress()
        require(manifest["source_stable"], "Source, build, helper, baseline, dependency, or original evidence changed during capture")
        require(manifest["source_before_git"]["revision"] == manifest["source_after_git"]["revision"], "Checkout anchor changed")
        require(manifest["sdl_before"] == manifest["sdl_after"], "Pinned dependency identity changed")
        require(sha(candidate) == sha(executable) and sha(helper_copy) == sha(Path(__file__)), "Retained binary/helper copy changed")
        require(len(manifest["records"]) == 9 and len(manifest["closed_comparisons"]) == 2, "Incomplete gallery")
        manifest["state"] = "passed"
    except BaseException as error:
        manifest["state"] = "failed"
        manifest["first_failure"] = {"type": type(error).__name__, "message": str(error), "observed_utc": utc_now()}
        new_bytes(evidence / "first-failure.txt", traceback.format_exc().encode("utf-8"))
        if frozen is not None and "inputs_after" not in manifest:
            try:
                manifest["inputs_after"] = snapshot(repo, build, executable, baseline, original, original_gallery, assets, sdl_root)
                manifest["source_stable"] = frozen == manifest["inputs_after"]
                manifest["inputs_after_recorded_utc"] = utc_now()
            except Exception as stability_error:
                manifest["stability_observation_failure"] = str(stability_error)
        print(f"Capture stopped at first failure: {error}. All partial evidence retained in {evidence}", file=sys.stderr)
    finally:
        manifest.update(finished_utc=utc_now(), elapsed_seconds=time.monotonic() - started)
        progress()
        final_bytes = json_bytes(manifest)
        new_bytes(evidence / "manifest.json", final_bytes)
        new_bytes(gallery / "manifest.json", final_bytes)
    if manifest["state"] != "passed":
        return 1
    print("Saved nine actual final-source captures, two exact closed pairs, and capture-time provenance.", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
