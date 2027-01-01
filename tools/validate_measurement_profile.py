#!/usr/bin/env python3
"""Admit a measurement calibration profile (data/measurement-profile.schema.json).

With --files DIR it also checks every listed recording's SHA-256.
"""

import argparse
import hashlib
import math
import pathlib
import re
import sys

from capture_common import DataError, parse_json_bytes

EVIDENCE = ("hardware_measurement", "circuit_or_geometry", "manufacturer_document",
            "software_measurement", "provisional_estimate", "creative_choice")
INSTRUMENT = ("organ", "ao28_revision", "leslie", "service_condition", "mains", "warmup_minutes")
TOP = ("schema_version", "profile_id", "revision", "source_kind", "instrument", "datasets",
       "quantities")


def require(condition, message):
    if not condition:
        raise DataError(message)


def text(value):
    return type(value) is str and bool(value.strip())


def number(value):
    return type(value) in (int, float) and math.isfinite(value)


def validate(profile):
    require(type(profile) is dict and set(profile) == set(TOP), "top-level keys must be " + str(TOP))
    require(profile["schema_version"] == 1, "unsupported schema_version")
    require(text(profile["profile_id"]), "profile_id is empty")
    require(type(profile["revision"]) is int and profile["revision"] >= 1, "bad revision")
    kind = profile["source_kind"]
    require(kind in ("hardware", "synthetic"), "source_kind must be hardware or synthetic")
    instrument = profile["instrument"]
    require(type(instrument) is dict, "instrument must be an object")
    for key in INSTRUMENT:
        value = instrument.get(key)
        require(text(value) or number(value), f"instrument.{key} is not documented")

    roles, sessions, hashes = {}, {}, {}
    require(type(profile["datasets"]) is list and profile["datasets"], "no datasets")
    for data in profile["datasets"]:
        require(type(data) is dict and text(data.get("id")) and data["id"] not in roles,
                "dataset ids must be unique text")
        role = data.get("role")
        require(role in ("calibration", "validation"), "dataset role is invalid")
        roles[data["id"]] = role
        require(text(data.get("session_id")), "dataset has no session_id")
        require(sessions.setdefault(data["session_id"], role) == role,
                "one session feeds both calibration and validation")
        require(type(data.get("files")) is list and data["files"], "dataset has no files")
        for item in data["files"]:
            require(type(item) is dict and text(item.get("name")) and
                    type(item.get("sha256")) is str and
                    re.fullmatch(r"[0-9a-f]{64}", item["sha256"]), "file needs name and sha256")
            require(hashes.setdefault(item["sha256"], role) == role,
                    "one recording feeds both calibration and validation")
    require("validation" in roles.values(), "no held-out validation dataset")

    names = set()
    require(type(profile["quantities"]) is list and profile["quantities"], "no quantities")
    for item in profile["quantities"]:
        require(type(item) is dict and text(item.get("name")) and item["name"] not in names,
                "quantity names must be unique text")
        name = item["name"]
        names.add(name)
        values = item.get("value")
        values = values if type(values) is list else [values]
        require(values and all(map(number, values)), f"{name}: value must be finite")
        require(text(item.get("unit")), f"{name}: no unit")
        require(item.get("evidence") in EVIDENCE, f"{name}: unknown evidence class")
        sources = item.get("datasets")
        require(type(sources) is list and all(s in roles for s in sources),
                f"{name}: unknown dataset")
        require(all(roles[s] == "calibration" for s in sources),
                f"{name}: fitted from held-out material")
        if item["evidence"] == "hardware_measurement":
            require(kind == "hardware", f"{name}: synthetic data cannot be a hardware measurement")
            require(sources, f"{name}: measurement cites no recording")
            uncertainty = item.get("uncertainty")
            require(number(uncertainty) and uncertainty >= 0, f"{name}: needs an uncertainty")
    return profile


def check_files(profile, directory):
    root = pathlib.Path(directory)
    for data in profile["datasets"]:
        for item in data["files"]:
            path = root / item["name"]
            require(path.resolve().is_relative_to(root.resolve()), "file escapes the directory")
            digest = hashlib.sha256()
            with path.open("rb") as stream:
                for chunk in iter(lambda: stream.read(1 << 20), b""):
                    digest.update(chunk)
            require(digest.hexdigest() == item["sha256"], f"{item['name']}: sha256 mismatch")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile")
    parser.add_argument("--files", help="directory holding the listed recordings")
    args = parser.parse_args(argv)
    try:
        profile = validate(parse_json_bytes(pathlib.Path(args.profile).read_bytes()))
        if args.files:
            check_files(profile, args.files)
    except (DataError, OSError) as error:
        print(f"rejected: {error}", file=sys.stderr)
        return 1
    print(f"admitted {profile['profile_id']} revision {profile['revision']} "
          f"({profile['source_kind']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
