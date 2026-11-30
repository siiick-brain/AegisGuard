"""Start a local deathmatch with three bots, an optional cheater and the Godot client."""

import argparse
import os
import subprocess
from pathlib import Path

from tools.cheatsim.live import CHEATS
from tools.evaluate_sim import ROOT, Lab, bots_in_background, client_config, run_godot

DEMO_SEED = 4171


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--godot", type=Path, required=True)
    parser.add_argument("--cheat", choices=CHEATS, help="replace the third bot with an obvious cheater")
    parser.add_argument("--seconds", type=float, default=300.0)
    parser.add_argument("--headless", action="store_true", help="run the client in --match mode and exit")
    parser.add_argument("--record", type=Path, help="write a Movie Maker AVI of this many --seconds")
    options = parser.parse_args()
    binary = options.build_dir / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    plans = [{"run_id": f"demo-bot-{i}", "seed": DEMO_SEED + i, "duration_s": options.seconds, "hunt": True}
             for i in range(3)]
    if options.cheat:
        plans[2].update(cheat=options.cheat, preset="obvious", run_id=f"demo-{options.cheat}")
    with Lab(binary, 4, "demo", {"deathmatch": True}) as lab:
        print(f"server on 127.0.0.1:{lab.port}, admin on {lab.admin_port}, logs in {lab.directory}")
        bots = bots_in_background(lab, plans, 1)
        if options.headless:
            code, lines = run_godot(options.godot, lab, lab.port, "--match", options.seconds + 10)
            print("\n".join(line for line in lines if line.startswith(("round_end", "result="))))
            print(f"client exit code {code}")
        else:
            config = client_config(lab, lab.port)
            # Movie Maker renders every frame at a fixed rate, so the frame count sets the length.
            movie = ["--write-movie", str(options.record.resolve()), "--fixed-fps", "20",
                     "--quit-after", str(int(options.seconds * 20))] if options.record else []
            subprocess.run([str(options.godot), "--path", str(ROOT / "client"), *movie,
                            "--", "--config", str(config)], check=False)
        bots.join(timeout=options.seconds + 10)
        detections = lab.detections()
    for detection in detections[:20]:
        print(f"detection player={detection['player_id']} rule={detection['rule']} level={detection['level']}")
    print(f"{len(detections)} detections")


if __name__ == "__main__":
    main()
