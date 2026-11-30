"""Check that each implemented wave 2 control names a registered test."""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

ROW = re.compile(r"^\|\s*([^|]+?)\s*\|\s*`([A-Za-z0-9_./:\[\]-]+)`\s*\|$")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    args = parser.parse_args()
    registry = subprocess.run(
        ["ctest", "--test-dir", str(args.build_dir), "--show-only=json-v1"],
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    registered = {entry["name"] for entry in json.loads(registry.stdout)["tests"]}
    repo = Path(__file__).resolve().parents[2]
    collected = subprocess.run(
        [sys.executable, "-m", "pytest", "--collect-only", "-q", "tests/python"],
        cwd=repo,
        check=True,
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    registered.update(
        line for line in collected.stdout.splitlines() if line.startswith("tests/python/")
    )
    document = Path(__file__).with_name("wave-2.md").read_text(encoding="utf-8")
    rows = [line for line in document.splitlines() if line.startswith("|")][2:]
    if not rows:
        print("FAIL: no control rows")
        return 1

    failed = False
    for row in rows:
        match = ROW.fullmatch(row)
        if not match or match[2] not in registered:
            print(f"FAIL: {row}")
            failed = True
        else:
            print(f"PASS: {match[1]} -> {match[2]}")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
