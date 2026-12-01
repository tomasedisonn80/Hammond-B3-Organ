#!/usr/bin/env python3
"""Read-only pre-alpha worker-record consistency checker (Python 3.10+).

Progress accepts an incomplete, ordered A001..A100 prefix. --strict requires
all 100 distinct records completed, with accepted note hashes verified. Each
invocation reads assignments.json once; its SHA-256 identifies that snapshot.
Concurrent partial writes can fail validation: this tool never retries, repairs,
accepts, rewrites or creates records. Running notes need not exist; if supplied,
their paths must be canonical and any supplied hash is checked.

Only local records and note bytes are checked, not external dispatch, historical
concurrency, independent authorship/review, test quality, CI, product quality,
publication or fidelity. Exact current-session paths and static symlink checks
reject path aliases observed at inspection. Concurrent ancestor replacement is
not isolated; run against a stable, trusted checkout. Copied text and the truth
of acceptance prose are not assessed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import stat


SESSION = Path("docs/development/2026-12-01-prealpha")
EXPECTED_IDS = tuple(f"A{number:03d}" for number in range(1, 101))
AGENT = re.compile(r"/root/[a-z0-9_]+\Z")
SHA1 = re.compile(r"[0-9a-fA-F]{40}\Z")
SHA256 = re.compile(r"[0-9a-fA-F]{64}\Z")
SCOPE = (
    "Local record and note-byte consistency only; no proof of external dispatch, "
    "historical concurrency, authorship/review, test quality, CI, product quality, "
    "publication or fidelity."
)


def unique_object(pairs: list[tuple[str, object]]) -> dict:
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key: {key!r}")
        result[key] = value
    return result


def reject_constant(value: str) -> None:
    raise ValueError(f"non-finite JSON constant: {value}")


def finite_float(value: str) -> float:
    number = float(value)
    if not math.isfinite(number):
        raise ValueError(f"non-finite JSON number: {value}")
    return number


def nonblank(value: object) -> bool:
    return isinstance(value, str) and bool(value.strip())


def read_regular(repo: Path, relative: Path) -> bytes:
    """Check static path components and the opened file; no namespace isolation."""
    path = repo
    for index, part in enumerate(relative.parts):
        path /= part
        mode = path.lstat().st_mode
        expected_type = stat.S_ISREG if index == len(relative.parts) - 1 else stat.S_ISDIR
        if not expected_type(mode):
            raise ValueError(f"not a regular file/directory, or symlink: {path}")
    # Nonblocking open also prevents a substituted FIFO from blocking. Where
    # supported, O_NOFOLLOW rejects a final-component symlink swap at open time.
    flags = os.O_RDONLY | getattr(os, "O_BINARY", 0)
    flags |= getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    with os.fdopen(os.open(path, flags), "rb") as stream:
        if not stat.S_ISREG(os.fstat(stream.fileno()).st_mode):
            raise ValueError(f"opened file is not regular: {path}")
        return stream.read()


def check_note(repo: Path, record: dict, label: str, errors: list[str]) -> bool:
    expected = f"notes/{record['id']}.md"
    if record.get("note") != expected:
        errors.append(f"{label}: note must be exactly {expected!r}")
        return False
    pinned = record.get("status") == "completed" or "note_sha256" in record
    try:
        raw = read_regular(repo, SESSION / expected)
    except FileNotFoundError as exc:
        if pinned:
            errors.append(f"{label}: required note is missing: {exc}")
        return False
    except (OSError, ValueError) as exc:
        errors.append(f"{label}: cannot read a regular current-session note: {exc}")
        return False
    if not pinned:
        return False  # Running bytes without a hash are not completed evidence.
    digest = record.get("note_sha256")
    if not isinstance(digest, str) or SHA256.fullmatch(digest) is None:
        errors.append(f"{label}: note_sha256 must contain exactly 64 hex characters")
        return False
    if hashlib.sha256(raw).hexdigest() != digest.lower():
        errors.append(f"{label}: note SHA-256 mismatch")
        return False
    return True


def check_session(repo: Path, strict: bool = False) -> dict:
    errors: list[str] = []
    result = {
        "session": SESSION.name,
        "strict": strict,
        "ledger_sha256": None,
        "recorded": 0,
        "distinct_workers": 0,
        "completed": 0,
        "running": 0,
        "completed_notes_verified": 0,
        "unrecorded": 100,
        "valid": False,
        "complete": False,
        "errors": errors,
        "scope": SCOPE,
    }
    try:
        repo = repo.resolve(strict=True)
        result["repository"] = str(repo)
        raw = read_regular(repo, SESSION / "assignments.json")
        result["ledger_sha256"] = hashlib.sha256(raw).hexdigest()
        data = json.loads(raw.decode("utf-8"), object_pairs_hook=unique_object,
                          parse_constant=reject_constant, parse_float=finite_float)
    except (OSError, RuntimeError, UnicodeError, ValueError, RecursionError) as exc:
        errors.append(f"Cannot read unambiguous JSON ledger: {exc}")
        return result
    if not isinstance(data, dict):
        errors.append("Ledger root must be an object")
        return result
    for field, expected in (("requested_workers", 100), ("concurrency", 3)):
        if type(data.get(field)) is not int or data[field] != expected:
            errors.append(f"{field} must be the integer {expected}")
    base = data.get("base_commit")
    if not isinstance(base, str) or SHA1.fullmatch(base) is None:
        errors.append("base_commit must contain exactly 40 hex characters")
    records = data.get("workers")
    if not isinstance(records, list):
        errors.append("workers must be an array of recorded worker objects")
        return result
    result["recorded"] = len(records)
    result["unrecorded"] = max(0, 100 - len(records))
    if len(records) > 100:
        errors.append("More than 100 worker records")
    ids: set[str] = set()
    agents: set[str] = set()
    for index, record in enumerate(records):
        label = f"workers[{index}]"
        if not isinstance(record, dict):
            errors.append(f"{label}: worker record must be an object")
            continue
        worker = record.get("id")
        valid_id = isinstance(worker, str) and worker in EXPECTED_IDS
        if not valid_id:
            errors.append(f"{label}: id must be exactly A001 through A100")
        else:
            label += f" ({worker})"
            if worker in ids:
                errors.append(f"{label}: duplicate worker id")
            ids.add(worker)
        if index >= 100 or worker != EXPECTED_IDS[index]:
            errors.append(f"{label}: ids must form the ordered, gap-free A001..A100 prefix")
        agent = record.get("agent")
        if not isinstance(agent, str) or AGENT.fullmatch(agent) is None:
            errors.append(f"{label}: agent must be canonical /root/<lowercase_task_name>")
        else:
            if agent in agents:
                errors.append(f"{label}: duplicate canonical agent identity")
            agents.add(agent)
        if not nonblank(record.get("task")):
            errors.append(f"{label}: task must be a nonblank string")
        status = record.get("status")
        if status not in ("running", "completed"):
            errors.append(f"{label}: status must be running or completed")
        else:
            result[status] += 1
        if status == "completed" or "acceptance" in record:
            if not nonblank(record.get("acceptance")):
                errors.append(f"{label}: acceptance must be a nonblank string")
        if valid_id and (status == "completed" or "note" in record or "note_sha256" in record):
            if check_note(repo, record, label, errors) and status == "completed":
                result["completed_notes_verified"] += 1
    result["distinct_workers"] = len(ids)
    if result["running"] > 3:
        errors.append("More than three records are running; historical concurrency is unverified")
    closed = (len(records) == len(ids) == len(agents) == 100
              and result["completed"] == result["completed_notes_verified"] == 100
              and result["running"] == 0)
    if strict and not closed:
        errors.append("Strict closure requires exactly 100 distinct completed workers and verified notes")
    result["valid"] = not errors
    result["complete"] = closed and not errors
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[3],
                        help="repository root (defaults to this checker's repository)")
    parser.add_argument("--strict", action="store_true",
                        help="require all 100 recorded workers completed with verified notes")
    args = parser.parse_args()
    result = check_session(args.repo, args.strict)
    print(json.dumps(result, ensure_ascii=True, separators=(",", ":")))
    return int(not result["valid"])


if __name__ == "__main__":
    raise SystemExit(main())
