"""Play normal input, then each obvious cheat, against a local server. One line each."""

import argparse
import os
import sys
from pathlib import Path

from tools.cheatsim.live import CHEATS
from tools.evaluate_sim import FLAG, LEVELS, ROOT, join, run_cohort

# A calibration seed: demos never consume the frozen evaluation seeds.
DEMO_SEED = 4171
T1_CHEATS = {"speed", "teleport", "aim_snap", "flood"}
NAMES = {level: name for name, level in LEVELS.items()}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    options = parser.parse_args()
    binary = options.build_dir / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    failures = 0
    for cheat in ("off", *CHEATS):
        plan = {"run_id": f"demo-{cheat}", "seed": DEMO_SEED, "duration_s": 6.0}
        if cheat != "off":
            plan.update(cheat=cheat, preset="obvious")
        outcome = run_cohort(binary, f"demo-{cheat}", [plan, {"run_id": f"target-demo-{cheat}", "seed": DEMO_SEED + 1}])
        run = next(r for r in join(outcome["labels"], outcome["detections"])["runs"] if r["run_id"] == plan["run_id"])
        level = NAMES.get(run["highest_level"], "none")
        rules = ",".join(run["rules"]) or "none"
        if cheat == "off":
            verdict = "PASS" if run["highest_level"] < LEVELS["throttle"] else "WARN"
            print(f"{verdict} normal play: highest={level} rules={rules}")
            continue
        caught = run["detected"] and run["within_window"]
        verdict = "PASS" if caught else ("FAIL" if cheat in T1_CHEATS else "MISS")
        failures += verdict == "FAIL"
        detail = f"after {run['time_to_detect_ms']} ms" if run["detected"] else "not flagged"
        print(f"{verdict} {cheat} obvious: {detail} highest={level} rules={rules}")
    print(f"T1 cheats not flagged at {NAMES[FLAG]} within 5 s: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
